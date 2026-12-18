"""JSON-RPC 2.0 client for the ShogiBoardQ automation socket.

The application listens on a local socket (Unix domain socket or Windows named
pipe) when started with ``--automation``. Messages are newline delimited.
"""

from __future__ import annotations

import asyncio
import ctypes
import json
import logging
import os
import socket
import stat
import struct
import subprocess
import sys
import time
from pathlib import Path
from typing import Any

from . import endpoint as endpoint_mod
from .environment import environment, unrestricted_ui_allowed
from .errors import ToolError

log = logging.getLogger(__name__)

CALL_TIMEOUT = 30.0
# How long call_queued waits for a queued UI operation to run before returning it as still pending.
QUEUED_WAIT = 3.0
LAUNCH_TIMEOUT = 30.0
EXIT_TIMEOUT = 3.0


def socket_path_problem(path: str) -> str | None:
    """Why the application would refuse to listen on the socket ``path`` (None when it would not).

    The limit comes from ``shogiboardq-cli environment`` (0 for Windows named pipes). Without the CLI
    the check is skipped and the application reports the problem itself.
    """
    try:
        limit = int(environment().get("max_socket_path_bytes") or 0)
    except ToolError:
        return None
    size = len(path.encode("utf-8", "surrogateescape"))
    if not limit or size <= limit:
        return None
    return (f"The automation socket path is {size} bytes, but ShogiBoardQ accepts at most {limit}: {path}. "
            "Set SHOGIBOARDQ_AUTOMATION_SOCKET to a shorter path.")


class AppError(ToolError):
    """A JSON-RPC error returned by the application."""

    def __init__(self, rpc_code: int, message: str, data: dict | None = None):
        # The application always names the error kind in data.slug (the same words as shogiboardq-cli).
        slug = (data or {}).get("slug") or "internal_error"
        super().__init__(slug, message, data)
        self.rpc_code = rpc_code


class AppClient:
    def __init__(self) -> None:
        self._reader: asyncio.StreamReader | None = None
        self._writer: asyncio.StreamWriter | None = None
        self._lock = asyncio.Lock()
        self._next_id = 1
        self._launched: subprocess.Popen | None = None
        self._socket_path: str | None = None
        self._launched_socket_path: str | None = None

    # ------------------------------------------------------------------ connection
    def is_connected(self) -> bool:
        return self._writer is not None and not self._writer.is_closing()

    def _candidate_sockets(self) -> list[str]:
        env = os.environ.get("SHOGIBOARDQ_AUTOMATION_SOCKET")
        if env:
            # 明示指定されたソケットが存在しない場合に他の実行中インスタンスへ暗黙フォールバックしない（M17）
            return [env]
        candidates: list[str] = []
        endpoint = endpoint_mod.read_endpoint()
        if endpoint and isinstance(endpoint.get("socket"), str):
            candidates.append(endpoint["socket"])
        try:
            candidates.append(endpoint_mod.default_socket_path())
        except ToolError as exc:  # shogiboardq-cli is needed to compute the default location
            log.info("default automation socket unavailable: %s", exc.message)
        seen: set[str] = set()
        return [c for c in candidates if not (c in seen or seen.add(c))]

    @staticmethod
    def pipe_address(name: str) -> str:
        """The Windows named pipe for a QLocalServer name (Qt adds the \\\\.\\pipe\\ prefix to bare names).

        Opening a bare name would open a file of that name in the current directory instead of the pipe.
        """
        prefix = "\\\\.\\pipe\\"
        return name if name.startswith(prefix) else prefix + name

    async def _open(self, socket_path: str) -> tuple[asyncio.StreamReader, asyncio.StreamWriter]:
        # Responses can be as large as the application's message limit (kifu text included).
        limit = int(environment()["max_message_bytes"])
        if sys.platform.startswith("win"):
            loop = asyncio.get_running_loop()
            reader = asyncio.StreamReader(limit=limit)
            protocol = asyncio.StreamReaderProtocol(reader)
            transport, _ = await loop.create_pipe_connection(  # type: ignore[attr-defined]
                lambda: protocol, self.pipe_address(socket_path))
            writer = asyncio.StreamWriter(transport, protocol, reader, loop)
            return reader, writer
        if hasattr(os, "getuid"):
            st = os.lstat(socket_path)
            if not stat.S_ISSOCK(st.st_mode):
                raise PermissionError(f"automation socket path is not a socket: {socket_path}")
            if st.st_uid != os.getuid():
                raise PermissionError(f"automation socket {socket_path} is not owned by the current user")
        reader, writer = await asyncio.open_unix_connection(socket_path, limit=limit)
        # 接続後の peer UID も検証し TOCTOU を防ぐ（L12 / L-7）
        if hasattr(os, "getuid"):
            sock = writer.get_extra_info("socket")
            peer_uid: int | None = None
            if sock is not None and hasattr(socket, "SO_PEERCRED"):
                creds = sock.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, struct.calcsize("iII"))
                _pid, peer_uid, _gid = struct.unpack("iII", creds)
            elif sock is not None and (
                sys.platform == "darwin" or sys.platform.startswith(("freebsd", "openbsd", "netbsd"))
            ):
                try:
                    libc = ctypes.CDLL(None)
                    getpeereid = libc.getpeereid
                    getpeereid.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]
                    getpeereid.restype = ctypes.c_int
                    euid = ctypes.c_uint32(0)
                    egid = ctypes.c_uint32(0)
                    if getpeereid(sock.fileno(), ctypes.byref(euid), ctypes.byref(egid)) == 0:
                        peer_uid = int(euid.value)
                    else:
                        peer_uid = -1
                except (OSError, AttributeError):
                    peer_uid = -1
            if peer_uid is not None and peer_uid != os.getuid():
                writer.close()
                try:
                    await asyncio.wait_for(writer.wait_closed(), timeout=1.0)
                except Exception:
                    pass
                raise PermissionError("automation socket peer is not owned by the current user")
        return reader, writer

    async def connect(self) -> None:
        if self.is_connected():
            return
        errors: list[str] = []
        for candidate in self._candidate_sockets():
            try:
                self._reader, self._writer = await asyncio.wait_for(self._open(candidate), timeout=3.0)
                self._socket_path = candidate
                log.info("connected to ShogiBoardQ automation socket %s", candidate)
                return
            except (OSError, asyncio.TimeoutError) as exc:
                errors.append(f"{candidate}: {exc}")
        await self._launch_and_connect(errors)

    async def _launch_and_connect(self, errors: list[str]) -> None:
        exe = os.environ.get("SHOGIBOARDQ_EXECUTABLE")
        if not exe:
            raise ToolError(
                "app_unavailable",
                "ShogiBoardQ is not running with --automation and SHOGIBOARDQ_EXECUTABLE is not set. "
                "Start `ShogiBoardQ --automation` yourself, or set SHOGIBOARDQ_EXECUTABLE so the server "
                "can launch it. Tried: " + "; ".join(errors),
            )
        exe_path = Path(exe)
        if not exe_path.exists():
            raise ToolError("app_unavailable", f"SHOGIBOARDQ_EXECUTABLE does not exist: {exe}")
        launched_now = False
        if self._launched is not None and self._launched.poll() is None:
            socket_path = self._socket_path or endpoint_mod.default_socket_path()
        else:
            socket_path = os.environ.get("SHOGIBOARDQ_AUTOMATION_SOCKET") or endpoint_mod.default_socket_path()
            # Fail now instead of waiting LAUNCH_TIMEOUT for an app that cannot listen there.
            problem = socket_path_problem(socket_path)
            if problem:
                raise ToolError("app_unavailable", problem)
            cmd = [str(exe_path), "--automation", "--automation-socket", socket_path]
            if unrestricted_ui_allowed():
                cmd.append("--automation-unrestricted")
            else:
                cmd.append("--automation-restricted")
            log.info("launching %s", " ".join(cmd))
            try:
                self._launched = subprocess.Popen(  # noqa: S603 - path comes from the operator's environment
                    cmd,
                    stdin=subprocess.DEVNULL,
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                    start_new_session=not sys.platform.startswith("win"),
                )
                self._launched_socket_path = socket_path
                launched_now = True
            except OSError as exc:
                raise ToolError("app_unavailable", f"Could not start ShogiBoardQ: {exc}") from exc
        deadline = time.monotonic() + LAUNCH_TIMEOUT
        last_error = ""
        while time.monotonic() < deadline:
            if self._launched is not None and self._launched.poll() is not None:
                raise ToolError(
                    "app_unavailable",
                    f"ShogiBoardQ exited with code {self._launched.returncode} right after launch. "
                    "Run it manually with --automation to see the error.",
                )
            try:
                self._reader, self._writer = await asyncio.wait_for(self._open(socket_path), timeout=2.0)
                self._socket_path = socket_path
                log.info("connected to launched ShogiBoardQ at %s", socket_path)
                return
            except (OSError, asyncio.TimeoutError) as exc:
                last_error = str(exc)
                await asyncio.sleep(0.3)
        if launched_now:
            # Nobody can reach the app we just started, so it would keep running without the automation API
            # (it is in its own session and outlives this server). Stop exactly that child.
            process = self._launched
            self._launched = None
            self._launched_socket_path = None
            if process is not None:
                await asyncio.to_thread(self._terminate, process)
        raise ToolError("app_unavailable", f"ShogiBoardQ did not open {socket_path} within {LAUNCH_TIMEOUT:.0f} s: {last_error}")

    async def close(self) -> None:
        if self._writer is not None:
            try:
                self._writer.close()
                await asyncio.wait_for(self._writer.wait_closed(), timeout=1.0)
            except Exception:  # pragma: no cover - best effort
                pass
        self._reader = None
        self._writer = None

    async def shutdown(self) -> None:
        """Close the connection, quitting the app only if we launched it and the operator asked for it."""
        process = self._launched
        stop_owned = process is not None and os.environ.get("SHOGIBOARDQ_QUIT_APP_ON_EXIT") == "1"
        if (stop_owned and process.poll() is None and self.is_connected()
                and self._socket_path == self._launched_socket_path):
            try:
                # Do not reconnect here: call() could launch a replacement or find somebody else's app.
                await asyncio.wait_for(self._quit_connected(), timeout=5.0)
            except Exception:  # pragma: no cover - best effort
                pass
        await self.close()
        if stop_owned:
            # A successful RPC only queues quit; the process may still hang while shutting down.
            # Reap exactly the Popen child we own, never a PID taken from an endpoint file.
            await asyncio.to_thread(self._wait_for_exit, process)
            self._launched = None
            self._launched_socket_path = None

    async def _quit_connected(self) -> None:
        async with self._lock:
            await self._call_locked("app.quit", None)

    @staticmethod
    def _wait_for_exit(process: subprocess.Popen) -> None:
        try:
            process.wait(timeout=EXIT_TIMEOUT)
            return
        except subprocess.TimeoutExpired:
            log.warning("Launched ShogiBoardQ did not quit; terminating PID %s", process.pid)
        AppClient._terminate(process)

    @staticmethod
    def _terminate(process: subprocess.Popen) -> None:
        if process.poll() is not None:
            return
        try:
            process.terminate()
            process.wait(timeout=EXIT_TIMEOUT)
        except subprocess.TimeoutExpired:
            log.warning("Launched ShogiBoardQ ignored termination; killing PID %s", process.pid)
            process.kill()
            process.wait(timeout=EXIT_TIMEOUT)

    # ------------------------------------------------------------------ calls
    async def call(self, method: str, params: dict[str, Any] | None = None, timeout: float = CALL_TIMEOUT) -> Any:
        async with self._lock:
            await self.connect()
            try:
                return await asyncio.wait_for(self._call_locked(method, params), timeout=timeout)
            except (ConnectionError, asyncio.IncompleteReadError, asyncio.TimeoutError, OSError) as exc:
                await self.close()
                if isinstance(exc, asyncio.TimeoutError):
                    raise ToolError(
                        "timeout",
                        f"ShogiBoardQ did not answer {method} within {timeout:.0f} s. A modal dialog may be open; "
                        "use list_dialogs / capture_screenshot to inspect it.",
                    ) from exc
                raise ToolError("app_disconnected", f"Connection to ShogiBoardQ was lost during {method}: {exc}") from exc

    async def call_queued(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]:
        """Call a method that queues a UI operation, and wait until the operation has run.

        The application answers before it performs the operation, so that operations which open a
        modal dialog still answer. Its answer names the operation (``interaction``); poll
        ``ui.interaction`` until the operation ran. A failure at run time (the target became hidden,
        disabled or blocked by a dialog, or was closed) raises the application's error. An operation
        that is still running, because it opened a modal dialog, is returned with ``state`` "running".
        """
        result = await self.call(method, params)
        interaction = result.get("interaction") if isinstance(result, dict) else None
        if interaction is None:
            return result
        loop = asyncio.get_running_loop()
        deadline = loop.time() + QUEUED_WAIT
        while True:
            status = await self.call("ui.interaction", {"id": interaction})
            state = status.get("state")
            if state in ("failed", "cancelled"):
                error = status.get("error") or {}
                raise AppError(int(error.get("code", -32603)), str(error.get("message", "The operation failed")),
                               error.get("data"))
            if state in ("done", "running") or loop.time() >= deadline:
                result["state"] = state
                return result
            await asyncio.sleep(0.01)

    async def _call_locked(self, method: str, params: dict[str, Any] | None) -> Any:
        assert self._reader is not None and self._writer is not None
        request_id = self._next_id
        self._next_id += 1
        message = {"jsonrpc": "2.0", "id": request_id, "method": method}
        if params:
            message["params"] = params
        self._writer.write((json.dumps(message, ensure_ascii=False) + "\n").encode("utf-8"))
        await self._writer.drain()
        while True:
            try:
                line = await self._reader.readline()
            except ValueError as exc:
                await self.close()
                raise ToolError("app_response_too_large", f"Application response exceeds {environment()['max_message_bytes']} bytes. "
                                "Reduce max_widgets, max_rows or max_chars and try again.") from exc
            if not line:
                raise ConnectionError("connection closed by ShogiBoardQ")
            try:
                response = json.loads(line.decode("utf-8"))
            except ValueError:
                log.warning("ignoring non-JSON line from app: %r", line[:200])
                continue
            if not isinstance(response, dict) or response.get("id") != request_id:
                log.debug("ignoring unrelated message: %r", response)
                continue
            if "error" in response:
                error = response["error"] or {}
                raise AppError(int(error.get("code", -32603)), str(error.get("message", "error")), error.get("data"))
            return response.get("result")
