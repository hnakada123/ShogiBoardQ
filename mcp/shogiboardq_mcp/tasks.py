"""Official MCP Tasks extension (``io.modelcontextprotocol/tasks``, SEP-2663).

Advertised under ``ServerCapabilities.extensions["io.modelcontextprotocol/tasks"]``.
When a 2026-07-28 client declares the extension and requests task-augmented
``tools/call`` execution, the server returns a ``resultType: "task"`` handle and
serves ``tasks/get``, ``tasks/result``, ``tasks/cancel``, ``tasks/list``, and
``tasks/update``.

Long-running ShogiBoardQ tools (``analyze_position``, ``analyze_kifu``,
``search_mate``, ``generate_tsume``) automatically bind their underlying
``JobManager`` subprocess so ``tasks/get`` tracks real progress, ``tasks/result``
returns the final analysis/search result, and ``tasks/cancel`` stops the engine
subprocess cleanly.
"""

from __future__ import annotations

import asyncio
import logging
import time
import uuid
from collections.abc import Awaitable, Callable, Mapping
from dataclasses import dataclass, field
from datetime import datetime, timezone
from typing import Any, Literal

import mcp.types as types
from mcp.server.context import ServerRequestContext
from mcp.shared.exceptions import MCPError
from mcp_types.version import MODERN_PROTOCOL_VERSIONS
from pydantic import ConfigDict, Field, ValidationError

from . import formatting as fmt
from .jobs import JobManager
from .pagination import paginate

log = logging.getLogger(__name__)

TASKS_EXTENSION_ID = "io.modelcontextprotocol/tasks"
TASKS_EXTENSION_SETTINGS: dict[str, Any] = {
    "list": {},
    "cancel": {},
    "update": {},
    "requests": {
        "tools": {
            "call": {},
        }
    },
}

TaskStatusLiteral = Literal["working", "input_required", "completed", "failed", "cancelled"]

MAX_CONCURRENT_TASKS = 16
MAX_RETAINED_TASKS = 64
DEFAULT_TTL_MS = 30 * 60 * 1000
MAX_TTL_MS = 24 * 60 * 60 * 1000
DEFAULT_POLL_INTERVAL_MS = 500
RESULT_WAIT_TIMEOUT_SECONDS = 300.0

# Mapping from async job-starter tool -> (result tool name, default query kwargs)
_JOB_STARTER_FINALIZERS: dict[str, tuple[str, dict[str, Any]]] = {
    "analyze_position": ("analysis_result", {"max_pv_moves": 12}),
    "analyze_kifu": ("kifu_analysis_result", {"offset": 0, "max_positions": 100, "max_pv_moves": 12}),
    "search_mate": ("mate_status", {}),
    "generate_tsume": ("tsume_generation_status", {"max_positions": 100}),
}


def _utc_now_iso() -> str:
    return datetime.now(timezone.utc).isoformat().replace("+00:00", "Z")


class TaskUpdateRequestParams(types.RequestParams):
    """Parameters for ``tasks/update`` when answering an ``input_required`` task."""

    model_config = ConfigDict(populate_by_name=True, extra="allow")

    task_id: str = Field(alias="taskId")
    input_responses: dict[str, Any] | None = Field(default=None, alias="inputResponses")


ToolExecutor = Callable[
    [ServerRequestContext[Any, Any], types.CallToolRequestParams],
    Awaitable[types.CallToolResult | types.InputRequiredResult],
]


@dataclass
class TaskRecord:
    task_id: str
    tool_name: str
    status: TaskStatusLiteral
    created_at: str
    last_updated_at: str
    ttl: int
    poll_interval: int
    created_mono: float = field(default_factory=time.monotonic)
    finished_mono: float | None = None
    status_message: str | None = None
    result: dict[str, Any] | None = None
    error_message: str | None = None
    job_id: str | None = None
    input_requests: dict[str, Any] | None = None
    pending_request_state: str | None = None
    original_params: types.CallToolRequestParams | None = None
    original_ctx: ServerRequestContext[Any, Any] | None = None
    asyncio_task: asyncio.Task[None] | None = None
    done_event: asyncio.Event = field(default_factory=asyncio.Event)

    def is_terminal(self) -> bool:
        return self.status in ("completed", "failed", "cancelled")

    def to_task_model(self) -> types.Task:
        return types.Task(
            taskId=self.task_id,
            status=self.status,
            statusMessage=self.status_message,
            createdAt=self.created_at,
            lastUpdatedAt=self.last_updated_at,
            ttl=self.ttl,
            pollInterval=self.poll_interval,
        )

    def to_wire_status(self, *, include_result: bool = True) -> dict[str, Any]:
        payload: dict[str, Any] = {
            "taskId": self.task_id,
            "status": self.status,
            "createdAt": self.created_at,
            "lastUpdatedAt": self.last_updated_at,
            "ttl": self.ttl,
            "pollInterval": self.poll_interval,
        }
        if self.status_message is not None:
            payload["statusMessage"] = self.status_message
        if self.status == "input_required" and self.input_requests is not None:
            payload["inputRequests"] = self.input_requests
        if include_result and self.status == "completed" and self.result is not None:
            payload["result"] = self.result
        if self.status == "failed" and self.error_message is not None:
            payload["error"] = {"code": types.INTERNAL_ERROR, "message": self.error_message}
        return payload


class TaskManager:
    """In-process manager backing the ``io.modelcontextprotocol/tasks`` extension."""

    def __init__(self, jobs: JobManager, execute_tool: ToolExecutor) -> None:
        self._jobs = jobs
        self._execute_tool = execute_tool
        self._tasks: dict[str, TaskRecord] = {}

    @staticmethod
    def client_declares_extension(ctx: ServerRequestContext[Any, Any]) -> bool:
        caps = ctx.session.client_capabilities
        if caps is None or not caps.extensions:
            return False
        return TASKS_EXTENSION_ID in caps.extensions

    @staticmethod
    def extract_task_request(
        ctx: ServerRequestContext[Any, Any],
        params: types.CallToolRequestParams,
    ) -> dict[str, Any] | None:
        """Return task metadata dict when the caller requested task-augmented execution."""
        if params.task is not None:
            return params.task.model_dump(by_alias=True, exclude_none=True)
        raw_params = ctx.params if isinstance(ctx.params, Mapping) else None
        if raw_params is not None:
            raw_task = raw_params.get("task")
            if isinstance(raw_task, Mapping):
                return dict(raw_task)
            raw_meta = raw_params.get("_meta")
            if isinstance(raw_meta, Mapping) and TASKS_EXTENSION_ID in raw_meta:
                meta_val = raw_meta[TASKS_EXTENSION_ID]
                if isinstance(meta_val, Mapping):
                    return dict(meta_val)
                if meta_val is True:
                    return {}
        return None

    def _purge(self) -> None:
        now = time.monotonic()
        for tid, rec in list(self._tasks.items()):
            if rec.finished_mono is not None and (now - rec.finished_mono) * 1000.0 > rec.ttl:
                del self._tasks[tid]
        finished = sorted(
            (r for r in self._tasks.values() if r.finished_mono is not None),
            key=lambda r: r.finished_mono or 0.0,
        )
        excess = len(finished) - MAX_RETAINED_TASKS
        for rec in finished[: max(0, excess)]:
            self._tasks.pop(rec.task_id, None)

    def _require_task(self, task_id: str) -> TaskRecord:
        self._purge()
        rec = self._tasks.get(task_id)
        if rec is None:
            raise MCPError(types.INVALID_PARAMS, f"Unknown or expired taskId: {task_id!r}")
        return rec

    @staticmethod
    def _coerce_ttl(task_req: Mapping[str, Any]) -> int:
        raw = task_req.get("ttl")
        if raw is None:
            raw = task_req.get("ttlMs")
        if isinstance(raw, int) and not isinstance(raw, bool) and raw > 0:
            return min(raw, MAX_TTL_MS)
        return DEFAULT_TTL_MS

    async def start_tool_task(
        self,
        ctx: ServerRequestContext[Any, Any],
        params: types.CallToolRequestParams,
        task_req: Mapping[str, Any],
    ) -> dict[str, Any]:
        """Launch a tool call as an asynchronous MCP Task and return a ``resultType: "task"`` handle."""
        if ctx.protocol_version not in MODERN_PROTOCOL_VERSIONS:
            raise MCPError(
                types.INVALID_REQUEST,
                "Task-augmented tools/call requires MCP protocol version 2026-07-28 or later",
            )
        if not self.client_declares_extension(ctx):
            raise MCPError(
                types.MISSING_REQUIRED_CLIENT_CAPABILITY,
                f"Client must declare extension {TASKS_EXTENSION_ID!r} to create tasks",
                data={
                    "requiredCapabilities": {
                        "extensions": {TASKS_EXTENSION_ID: {}},
                    }
                },
            )

        self._purge()
        active = sum(1 for r in self._tasks.values() if not r.is_terminal())
        if active >= MAX_CONCURRENT_TASKS:
            raise MCPError(
                types.INTERNAL_ERROR,
                f"Too many active tasks ({active}/{MAX_CONCURRENT_TASKS}); wait or cancel an existing task",
            )

        now_iso = _utc_now_iso()
        ttl_ms = self._coerce_ttl(task_req)
        rec = TaskRecord(
            task_id=f"task-{uuid.uuid4().hex[:12]}",
            tool_name=params.name,
            status="working",
            status_message=f"Running tool {params.name}",
            created_at=now_iso,
            last_updated_at=now_iso,
            ttl=ttl_ms,
            poll_interval=DEFAULT_POLL_INTERVAL_MS,
            original_params=params,
            original_ctx=ctx,
        )
        self._tasks[rec.task_id] = rec
        rec.asyncio_task = asyncio.create_task(self._run_task(rec, ctx, params))
        # Yield once so fast synchronous tools or immediate job reservations can register right away.
        await asyncio.sleep(0)
        return {
            "resultType": "task",
            **rec.to_wire_status(include_result=False),
            "task": rec.to_task_model().model_dump(by_alias=True, mode="json", exclude_none=True),
        }

    async def _run_task(
        self,
        rec: TaskRecord,
        ctx: ServerRequestContext[Any, Any],
        params: types.CallToolRequestParams,
    ) -> None:
        try:
            outcome = await self._execute_tool(ctx, params)
            if isinstance(outcome, types.InputRequiredResult):
                rec.status = "input_required"
                rec.status_message = f"Tool {params.name} requires additional input"
                rec.pending_request_state = outcome.request_state
                dumped_ir = outcome.model_dump(by_alias=True, mode="json", exclude_none=True)
                rec.input_requests = dumped_ir.get("inputRequests")
                rec.last_updated_at = _utc_now_iso()
                return

            # If this was an async job-starter tool and it succeeded, follow the underlying JobManager job
            # to completion and materialize the final result tool's CallToolResult.
            finalizer = _JOB_STARTER_FINALIZERS.get(params.name)
            if (
                finalizer is not None
                and not outcome.is_error
                and isinstance(outcome.structured_content, Mapping)
                and isinstance(outcome.structured_content.get("job_id"), str)
            ):
                job_id = str(outcome.structured_content["job_id"])
                rec.job_id = job_id
                rec.status_message = f"Running {params.name} (job {job_id})"
                rec.last_updated_at = _utc_now_iso()
                job = self._jobs.get(job_id)
                if job.task is not None:
                    await asyncio.shield(job.task)
                if rec.status == "cancelled" or job.state == "stopped":
                    self._finish_record(rec, "cancelled", f"Job {job_id} stopped")
                    return
                result_tool_name, extra_args = finalizer
                final_params = types.CallToolRequestParams(
                    name=result_tool_name,
                    arguments={"job_id": job_id, **extra_args},
                )
                final_outcome = await self._execute_tool(ctx, final_params)
                if isinstance(final_outcome, types.CallToolResult):
                    rec.result = final_outcome.model_dump(by_alias=True, mode="json", exclude_none=True)
                    if job.state == "failed" or final_outcome.is_error:
                        err_code = job.error_code or "job_failed"
                        rec.error_message = fmt.sanitize_error_message(err_code, job.error or "Task failed")
                        self._finish_record(rec, "failed", rec.error_message)
                    else:
                        self._finish_record(rec, "completed", f"Completed {params.name} (job {job_id})")
                    return

            rec.result = outcome.model_dump(by_alias=True, mode="json", exclude_none=True)
            if outcome.is_error:
                first_text = next(
                    (c.text for c in outcome.content if isinstance(c, types.TextContent)),
                    "Tool returned an error",
                )
                rec.error_message = first_text
                self._finish_record(rec, "failed", first_text)
            else:
                self._finish_record(rec, "completed", f"Completed {params.name}")
        except asyncio.CancelledError:
            if rec.status != "cancelled":
                self._finish_record(rec, "cancelled", "Task cancelled")
        except Exception as exc:  # pragma: no cover - defensive
            log.exception("background MCP task %s crashed", rec.task_id)
            rec.error_message = fmt.sanitize_error_message(
                "internal_error", f"Internal task error ({type(exc).__name__})"
            )
            self._finish_record(rec, "failed", rec.error_message)

    @staticmethod
    def _finish_record(rec: TaskRecord, status: TaskStatusLiteral, message: str | None) -> None:
        rec.status = status
        rec.status_message = message
        rec.last_updated_at = _utc_now_iso()
        rec.finished_mono = time.monotonic()
        rec.done_event.set()

    # ------------------------------------------------------------------ JSON-RPC handlers
    async def handle_get(
        self,
        _ctx: ServerRequestContext[Any, Any],
        params: types.GetTaskRequestParams,
    ) -> dict[str, Any]:
        rec = self._require_task(params.task_id)
        return rec.to_wire_status(include_result=True)

    async def handle_list(
        self,
        _ctx: ServerRequestContext[Any, Any],
        params: types.PaginatedRequestParams | None,
    ) -> types.ListTasksResult:
        self._purge()
        ordered = [r.to_task_model() for r in sorted(self._tasks.values(), key=lambda r: r.created_mono)]
        cursor = params.cursor if params is not None else None
        page, next_cursor = paginate(ordered, cursor)
        return types.ListTasksResult(tasks=page, nextCursor=next_cursor)

    async def handle_result(
        self,
        _ctx: ServerRequestContext[Any, Any],
        params: types.GetTaskPayloadRequestParams,
    ) -> dict[str, Any]:
        rec = self._require_task(params.task_id)
        if rec.status == "input_required":
            raise MCPError(types.INVALID_PARAMS, f"Task {rec.task_id!r} requires input via tasks/update first")
        if not rec.is_terminal():
            try:
                await asyncio.wait_for(rec.done_event.wait(), timeout=RESULT_WAIT_TIMEOUT_SECONDS)
            except asyncio.TimeoutError:
                raise MCPError(types.REQUEST_TIMEOUT, f"Task {rec.task_id!r} did not complete in time") from None
        if rec.status == "cancelled":
            raise MCPError(types.INVALID_REQUEST, f"Task {rec.task_id!r} was cancelled")
        if rec.status == "failed":
            if rec.result is not None:
                return dict(rec.result)
            raise MCPError(types.INTERNAL_ERROR, rec.error_message or f"Task {rec.task_id!r} failed")
        if rec.result is None:
            raise MCPError(types.INTERNAL_ERROR, f"Task {rec.task_id!r} completed without a payload")
        return dict(rec.result)

    async def handle_cancel(
        self,
        _ctx: ServerRequestContext[Any, Any],
        params: types.CancelTaskRequestParams,
    ) -> types.CancelTaskResult:
        rec = self._require_task(params.task_id)
        if not rec.is_terminal():
            rec.status = "cancelled"
            rec.status_message = "Task cancelled by client"
            if rec.job_id is not None:
                try:
                    await self._jobs.stop(rec.job_id)
                except Exception:
                    log.debug("failed to stop job %s for cancelled task %s", rec.job_id, rec.task_id)
            if rec.asyncio_task is not None and not rec.asyncio_task.done():
                rec.asyncio_task.cancel()
                try:
                    await rec.asyncio_task
                except asyncio.CancelledError:
                    pass
            if rec.finished_mono is None:
                self._finish_record(rec, "cancelled", "Task cancelled by client")
        return types.CancelTaskResult(
            taskId=rec.task_id,
            status=rec.status,
            statusMessage=rec.status_message,
            createdAt=rec.created_at,
            lastUpdatedAt=rec.last_updated_at,
            ttl=rec.ttl,
            pollInterval=rec.poll_interval,
        )

    async def handle_update(
        self,
        ctx: ServerRequestContext[Any, Any],
        params: TaskUpdateRequestParams,
    ) -> dict[str, Any]:
        rec = self._require_task(params.task_id)
        if rec.status != "input_required" or rec.original_params is None:
            raise MCPError(types.INVALID_PARAMS, f"Task {rec.task_id!r} is not waiting for input (status={rec.status})")
        # Validate and attach the client's inputResponses onto a resumed CallToolRequestParams.
        try:
            resumed = types.CallToolRequestParams.model_validate(
                {
                    "name": rec.original_params.name,
                    "arguments": rec.original_params.arguments,
                    "requestState": rec.pending_request_state,
                    "inputResponses": params.input_responses,
                }
            )
        except ValidationError:
            raise MCPError(types.INVALID_PARAMS, "Invalid inputResponses payload") from None
        rec.status = "working"
        rec.status_message = f"Resumed tool {rec.tool_name}"
        rec.input_requests = None
        rec.pending_request_state = None
        rec.last_updated_at = _utc_now_iso()
        rec.asyncio_task = asyncio.create_task(self._run_task(rec, ctx, resumed))
        await asyncio.sleep(0)
        return rec.to_wire_status(include_result=True)

    async def shutdown(self) -> None:
        for rec in list(self._tasks.values()):
            if not rec.is_terminal():
                rec.status = "cancelled"
                if rec.asyncio_task is not None and not rec.asyncio_task.done():
                    rec.asyncio_task.cancel()
                    try:
                        await rec.asyncio_task
                    except asyncio.CancelledError:
                        pass
                rec.done_event.set()
