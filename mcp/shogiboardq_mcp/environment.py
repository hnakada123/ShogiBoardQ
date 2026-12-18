"""Locations and limits of the running ShogiBoardQ, read from ``shogiboardq-cli environment``.

The CLI computes the automation socket, the endpoint file and the message limit exactly as the
application does (Qt's standard paths, ``SHOGIBOARDQ_CONFIG_HOME`` and friends), and lists the error
kinds shared by the CLI, the automation API and this server. Python reads it once per set of
environment variables instead of copying the values.
"""

from __future__ import annotations

import asyncio
import os
import subprocess

from ._subprocess import last_json_dict
from .cli_backend import cli_env, require_cli
from .errors import ToolError

# Variables that change what the application computes; a change re-reads the environment.
_RELEVANT = ("SHOGIBOARDQ_CONFIG_HOME", "SHOGIBOARDQ_AUTOMATION_SOCKET", "XDG_CONFIG_HOME", "XDG_RUNTIME_DIR",
             "HOME", "LOCALAPPDATA", "USERNAME", "SHOGIBOARDQ_CLI", "SHOGIBOARDQ_EXECUTABLE")

_CACHE: dict[tuple[str, ...], dict] = {}
_CACHE_MAX = 8


def _env_key() -> tuple[str, ...]:
    return tuple(os.environ.get(name, "") for name in _RELEVANT)


def _parse_environment_output(stdout: str, returncode: int | None) -> dict:
    data = last_json_dict(stdout, require_ok=True)
    if data is not None:
        return data
    raise ToolError("cli_failed", f"shogiboardq-cli environment exited with code {returncode} without a result")


def _store(key: tuple[str, ...], data: dict) -> dict:
    if len(_CACHE) >= _CACHE_MAX and key not in _CACHE:
        _CACHE.pop(next(iter(_CACHE)))
    _CACHE[key] = data
    return data


async def ensure_loaded() -> dict:
    """Asynchronously preload ``shogiboardq-cli environment`` so event-loop callers never block."""
    key = _env_key()
    cached = _CACHE.get(key)
    if cached is not None:
        return cached
    cli = require_cli()
    proc: asyncio.subprocess.Process | None = None
    try:
        proc = await asyncio.create_subprocess_exec(
            str(cli), "environment",
            stdout=asyncio.subprocess.PIPE,
            stderr=asyncio.subprocess.PIPE,
            env=cli_env(),
        )
        stdout_bytes, _ = await asyncio.wait_for(proc.communicate(), timeout=30)
    except asyncio.TimeoutError as exc:
        if proc is not None and proc.returncode is None:
            try:
                proc.kill()
            except ProcessLookupError:
                pass
            await proc.wait()
        raise ToolError("cli_failed", f"shogiboardq-cli environment timed out: {exc}") from exc
    except OSError as exc:
        raise ToolError("cli_failed", f"shogiboardq-cli environment failed: {exc}") from exc
    data = _parse_environment_output(stdout_bytes.decode("utf-8", errors="replace"), proc.returncode)
    return _store(key, data)


def environment() -> dict:
    """The JSON printed by ``shogiboardq-cli environment`` for the current environment variables."""
    key = _env_key()
    cached = _CACHE.get(key)
    if cached is not None:
        return cached
    cli = require_cli()
    try:
        out = subprocess.run([str(cli), "environment"], capture_output=True, text=True, timeout=30,
                             env=cli_env(), check=False)
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise ToolError("cli_failed", f"shogiboardq-cli environment failed: {exc}") from exc
    return _store(key, _parse_environment_output(out.stdout, out.returncode))


def unrestricted_ui_allowed() -> bool:
    """Whether the operator opted into unrestricted GUI automation via ``SHOGIBOARDQ_ALLOW_UNRESTRICTED_UI=1``."""
    return os.environ.get("SHOGIBOARDQ_ALLOW_UNRESTRICTED_UI") == "1"


def require_unrestricted_ui(message: str | None = None) -> None:
    """Raise ``ToolError('not_allowed')`` unless ``SHOGIBOARDQ_ALLOW_UNRESTRICTED_UI=1`` is set."""
    # Generic widget actions can open files, enable auto-save, register engines,
    # or accept dialogs. They cannot enforce a filesystem allowlist.
    if not unrestricted_ui_allowed():
        raise ToolError(
            "not_allowed",
            message
            or (
                "Generic GUI control is disabled in restricted mode. "
                "Use dedicated position/kifu tools. The operator may set "
                "SHOGIBOARDQ_ALLOW_UNRESTRICTED_UI=1 to grant full GUI control; "
                "GUI operations then have the application's filesystem permissions."
            ),
        )
