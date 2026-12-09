"""Locations and limits of the running ShogiBoardQ, read from ``shogiboardq-cli environment``.

The CLI computes the automation socket, the endpoint file and the message limit exactly as the
application does (Qt's standard paths, ``SHOGIBOARDQ_CONFIG_HOME`` and friends), and lists the error
kinds shared by the CLI, the automation API and this server. Python reads it once per set of
environment variables instead of copying the values.
"""

from __future__ import annotations

import asyncio
import json
import os
import subprocess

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
    for line in reversed(stdout.splitlines()):
        try:
            data = json.loads(line)
        except ValueError:
            continue
        if isinstance(data, dict) and data.get("ok"):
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
    try:
        proc = await asyncio.create_subprocess_exec(
            str(cli), "environment",
            stdout=asyncio.subprocess.PIPE,
            stderr=asyncio.subprocess.PIPE,
            env=cli_env(),
        )
        stdout_bytes, _ = await asyncio.wait_for(proc.communicate(), timeout=30)
    except (OSError, asyncio.TimeoutError) as exc:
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


def clear_cache() -> None:
    """Clear cached environment results (primarily for tests)."""
    _CACHE.clear()
