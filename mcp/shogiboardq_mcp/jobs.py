"""In-process job manager for long-running CLI commands.

Each job wraps ``shogiboardq-cli`` subprocesses that stream JSON Lines.
A whole-record analysis (analyze_kifu) is one analyze-kifu run that reports each position as it goes.
The manager keeps the latest state so status tools can answer immediately.

State machine::

    running -> finished   (CLI emitted result/finished)
    running -> failed     (CLI emitted error or exited unexpectedly)
    running -> stopping -> stopped   (stop/cancel requested)
"""

from __future__ import annotations

import asyncio
import json
import logging
import time
import uuid
from collections import deque
from collections.abc import Callable
from dataclasses import dataclass, field
from typing import Any

from ._subprocess import NEW_PROCESS_GROUP, force_kill_process
from .cli_backend import cli_env, require_cli
from .environment import environment
from .errors import ToolError

log = logging.getLogger(__name__)

MAX_CONCURRENT_JOBS = 4
MAX_RETAINED_JOBS = 64
RETENTION_SECONDS = 30 * 60
START_TIMEOUT_SECONDS = 30   # longest wait for the event a job start waits for (the CLI reads its input first)
STOP_GRACE_SECONDS = 6.0
KILL_GRACE_SECONDS = 3.0
MAX_EVENT_LINE_BYTES = 8 * 1024 * 1024
MAX_STDERR_LINE_CHARS = 4096
MAX_POSITIONS = 2000
MAX_JOB_RUNTIME_SECONDS = 3600.0


def _event_line_limit() -> int:
    try:
        limit = int(environment().get("max_message_bytes") or 0)
    except ToolError:
        return MAX_EVENT_LINE_BYTES
    return limit if limit > 0 else MAX_EVENT_LINE_BYTES


@dataclass
class Job:
    id: str
    kind: str
    args: list[str]
    summary: dict[str, Any]
    state: str = "running"
    created_at: float = field(default_factory=time.monotonic)
    finished_at: float | None = None
    process: asyncio.subprocess.Process | None = None
    task: asyncio.Task | None = None
    events: deque = field(default_factory=lambda: deque(maxlen=200))
    stderr_tail: deque = field(default_factory=lambda: deque(maxlen=40))
    data: dict[str, Any] = field(default_factory=dict)
    result: dict[str, Any] | None = None
    error: str | None = None
    error_code: str | None = None   # the error kind of the CLI's error event
    error_hint: str | None = None
    stop_requested: bool = False
    stdin_lock: asyncio.Lock = field(default_factory=asyncio.Lock)

    @property
    def elapsed_ms(self) -> int:
        end = self.finished_at or time.monotonic()
        return int((end - self.created_at) * 1000)

    def is_active(self) -> bool:
        return self.state in ("running", "stopping")

    def status_base(self) -> dict[str, Any]:
        base: dict[str, Any] = {
            "job_id": self.id,
            "kind": self.kind,
            "state": self.state,
            "elapsed_ms": self.elapsed_ms,
        }
        base.update(self.summary)
        if self.error:
            base["error"] = self.error
        if self.error_code:
            base["error_code"] = self.error_code
        return base


class JobManager:
    def __init__(self, *, on_change: Callable[[Job], None] | None = None) -> None:
        self._jobs: dict[str, Job] = {}
        self._on_change = on_change

    def _emit_change(self, job: Job) -> None:
        if self._on_change is not None:
            try:
                self._on_change(job)
            except Exception:  # pragma: no cover - defensive
                log.exception("job change listener raised for %s", job.id)

    # ------------------------------------------------------------------ lifecycle
    def _reserve(self, kind: str, args: list[str], summary: dict[str, Any]) -> Job:
        self._purge()
        active = [j for j in self._jobs.values() if j.is_active()]
        if len(active) >= MAX_CONCURRENT_JOBS:
            raise ToolError(
                "too_many_jobs",
                f"{len(active)} jobs are already running (limit {MAX_CONCURRENT_JOBS}). "
                "Wait for one to finish or cancel it with cancel_job.",
            )
        job = Job(id=f"{kind}-{uuid.uuid4().hex[:8]}", kind=kind, args=args, summary=summary)
        self._jobs[job.id] = job
        self._emit_change(job)
        return job

    @staticmethod
    async def _spawn(job: Job) -> None:
        cli = require_cli()
        try:
            job.process = await asyncio.create_subprocess_exec(
                str(cli), *job.args, "--stdin-control",
                stdin=asyncio.subprocess.PIPE,
                stdout=asyncio.subprocess.PIPE,
                stderr=asyncio.subprocess.PIPE,
                limit=_event_line_limit(),
                env=cli_env(),
                **NEW_PROCESS_GROUP,
            )
        except OSError as exc:
            raise ToolError("cli_failed", f"Could not start {cli}: {exc}") from exc

    async def start(self, kind: str, args: list[str], summary: dict[str, Any], until: str | None = None) -> Job:
        """Start a CLI job. Argument and engine errors surface in the call: it waits briefly, or until the event
        ``until`` (such as "started", after the CLI has read its input) arrives or the job ends."""
        job = self._reserve(kind, args, summary)
        job.task = asyncio.create_task(self._run_single(job))
        try:
            if until is None:
                await asyncio.wait_for(asyncio.shield(job.task), timeout=0.5)
            else:
                await asyncio.wait_for(self._wait_for_event(job, until), timeout=START_TIMEOUT_SECONDS)
        except asyncio.TimeoutError:
            if until is not None:
                await self.stop(job.id)
                raise ToolError("timeout", f"{kind} job did not emit {until!r} within {START_TIMEOUT_SECONDS} s")
        except asyncio.CancelledError:
            await self.stop(job.id)
            raise
        if job.state == "failed":
            # Preserve spawn ToolError codes (e.g. cli_not_found) and CLI error kinds (invalid_argument, engine_not_found, ...)
            details = {"hint": job.error_hint} if job.error_hint else None
            code = job.error_code or ("cli_failed" if not job.events else "job_failed")
            raise ToolError(code, job.error or "job failed to start", details)
        return job

    async def _run_single(self, job: Job) -> None:
        try:
            await self._spawn(job)
        except ToolError as exc:
            job.error = exc.message
            job.error_code = exc.code
            if exc.data and exc.data.get("hint"):
                job.error_hint = str(exc.data["hint"])
            job.state = "stopped" if job.stop_requested else "failed"
            job.finished_at = time.monotonic()
            self._emit_change(job)
            return
        except Exception as exc:
            job.error = str(exc)
            job.error_code = "cli_failed"
            job.state = "stopped" if job.stop_requested else "failed"
            job.finished_at = time.monotonic()
            self._emit_change(job)
            return
        if job.stop_requested and job.process and job.process.stdin:
            async with job.stdin_lock:
                if not job.process.stdin.is_closing():
                    try:
                        job.process.stdin.write(b"stop\n")
                        await job.process.stdin.drain()
                    except (BrokenPipeError, ConnectionResetError, OSError):
                        pass
        await self._pump(job)

    @staticmethod
    async def _wait_for_event(job: Job, name: str) -> None:
        while job.is_active() and name not in job.data:
            await asyncio.sleep(0.02)

    async def _pump(self, job: Job) -> None:
        proc = job.process
        assert proc is not None and proc.stdout is not None
        stderr_task = asyncio.create_task(self._drain_stderr(job))
        deadline = time.monotonic() + MAX_JOB_RUNTIME_SECONDS
        try:
            while True:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise TimeoutError(f"job exceeded maximum runtime of {int(MAX_JOB_RUNTIME_SECONDS)} s")
                line = await asyncio.wait_for(proc.stdout.readline(), timeout=remaining)
                if not line:
                    break
                text = line.decode("utf-8", "replace").strip()
                if not text:
                    continue
                try:
                    event = json.loads(text)
                except ValueError:
                    log.debug("job %s: non-JSON line: %s", job.id, text)
                    continue
                if isinstance(event, dict):
                    self._apply(job, event)
            await proc.wait()
        except TimeoutError as exc:
            job.error_code = "timeout"
            job.error = str(exc) or f"job exceeded maximum runtime of {int(MAX_JOB_RUNTIME_SECONDS)} s"
            job.state = "failed"
            await force_kill_process(proc)
        except Exception as exc:
            job.error_code = job.error_code or "job_failed"
            job.error = str(exc)
            job.state = "failed"
            await force_kill_process(proc)
        finally:
            await stderr_task
            if job.state in ("running", "stopping"):
                if job.stop_requested:
                    job.state = "stopped"
                else:
                    job.state = "failed"
                    job.error_code = job.error_code or "cli_failed"
                    tail = " | ".join(list(job.stderr_tail)[-3:])
                    job.error = f"shogiboardq-cli exited with code {proc.returncode} before reporting a result" + (
                        f" ({tail})" if tail else ""
                    )
            job.finished_at = time.monotonic()
            self._emit_change(job)

    async def _drain_stderr(self, job: Job) -> None:
        proc = job.process
        assert proc is not None and proc.stderr is not None
        # Read fixed-size chunks to EOF so a very long line never stalls the pipe or bloats memory.
        pending = bytearray()
        truncated = False
        while True:
            chunk = await proc.stderr.read(4096)
            if not chunk:
                break
            start = 0
            while True:
                nl = chunk.find(b"\n", start)
                piece = chunk[start:] if nl < 0 else chunk[start:nl]
                remaining = MAX_STDERR_LINE_CHARS - len(pending)
                if remaining > 0:
                    pending.extend(piece[:remaining])
                if len(piece) > remaining:
                    truncated = True
                if nl < 0:
                    break
                line = pending.decode("utf-8", "replace").rstrip("\r")
                if truncated:
                    line += "... (truncated)"
                job.stderr_tail.append(line)
                pending.clear()
                truncated = False
                start = nl + 1
        if pending or truncated:
            line = pending.decode("utf-8", "replace").rstrip("\r")
            if truncated:
                line += "... (truncated)"
            job.stderr_tail.append(line)

    def _apply(self, job: Job, event: dict[str, Any]) -> None:
        job.events.append(event)
        name = event.get("event")
        data = job.data
        if name == "started":
            data["started"] = event
        elif name == "info":
            lines = data.setdefault("lines", {})
            lines[int(event.get("multipv", 1))] = event
            for key in ("depth", "nodes", "nps", "time_ms"):
                if key in event:
                    data[key] = event[key]
        elif name == "progress":
            data["progress"] = event
        elif name == "position":
            positions = data.setdefault("positions", [])
            if len(positions) < MAX_POSITIONS:
                positions.append(event)
            else:
                data["positions_dropped"] = int(data.get("positions_dropped", 0)) + 1
        elif name == "result":
            job.result = event
            job.state = "stopped" if job.stop_requested else "finished"
        elif name == "finished":
            job.result = event
            job.state = "stopped" if (job.stop_requested or event.get("stopped")) else "finished"
        elif name == "error":
            job.error = event.get("message", "unknown error")
            job.error_code = event.get("code")
            job.error_hint = event.get("hint")
            job.state = "failed"
        if name in ("started", "result", "finished", "error"):
            self._emit_change(job)

    # ------------------------------------------------------------------ queries
    def get(self, job_id: str, expected_kind: str | None = None) -> Job:
        job = self._jobs.get(job_id)
        if job is None:
            raise ToolError("not_found", f"Unknown job_id {job_id!r}. Jobs expire 30 minutes after they finish.")
        if expected_kind is not None and job.kind != expected_kind:
            raise ToolError(
                "invalid_argument",
                f"job_id {job_id!r} refers to a {job.kind} job, expected {expected_kind}",
            )
        return job

    def list(self) -> list[Job]:
        self._purge()
        return sorted(self._jobs.values(), key=lambda j: j.created_at)

    def _purge(self) -> None:
        now = time.monotonic()
        for job_id, job in list(self._jobs.items()):
            if job.finished_at is not None and now - job.finished_at > RETENTION_SECONDS:
                del self._jobs[job_id]
        finished = sorted(
            (j for j in self._jobs.values() if j.finished_at is not None),
            key=lambda j: j.finished_at or 0.0,
        )
        excess = len(finished) - MAX_RETAINED_JOBS
        for job in finished[:max(0, excess)]:
            self._jobs.pop(job.id, None)

    # ------------------------------------------------------------------ control
    async def stop(self, job_id: str, expected_kind: str | None = None) -> Job:
        job = self.get(job_id, expected_kind=expected_kind)
        if not job.is_active():
            return job
        job.stop_requested = True
        job.state = "stopping"
        proc = job.process
        if proc is not None and proc.stdin is not None:
            async with job.stdin_lock:
                if not proc.stdin.is_closing():
                    try:
                        proc.stdin.write(b"stop\n")
                        await proc.stdin.drain()
                    except (BrokenPipeError, ConnectionResetError, OSError):
                        pass
        try:
            await asyncio.wait_for(asyncio.shield(job.task), timeout=STOP_GRACE_SECONDS)
        except asyncio.TimeoutError:
            proc = job.process
            if proc is not None and proc.returncode is None:
                proc.terminate()
            try:
                await asyncio.wait_for(asyncio.shield(job.task), timeout=KILL_GRACE_SECONDS)
            except asyncio.TimeoutError:
                proc = job.process
                if proc is not None and proc.returncode is None:
                    await force_kill_process(proc)
                await job.task
        return job

    async def shutdown(self) -> None:
        for job in list(self._jobs.values()):
            if job.is_active():
                try:
                    await self.stop(job.id)
                except Exception:  # pragma: no cover - best effort
                    log.exception("failed to stop job %s", job.id)
