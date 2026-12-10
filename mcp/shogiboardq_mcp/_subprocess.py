"""Shared subprocess helpers: process-group termination and trailing JSON extraction."""

from __future__ import annotations

import asyncio
import json
import os
import signal
from typing import Any

# Run the CLI in its own process group so a forced kill also ends any USI engine it spawned (POSIX only).
NEW_PROCESS_GROUP: dict[str, Any] = {"start_new_session": True} if os.name == "posix" else {}


def kill_process_group(proc: asyncio.subprocess.Process) -> None:
    """Terminate the CLI's process group so an engine ignoring EOF cannot outlive a killed CLI."""
    if not hasattr(os, "killpg") or proc.pid is None:
        return
    try:
        os.killpg(proc.pid, signal.SIGKILL)
    except (ProcessLookupError, PermissionError):
        pass


async def force_kill_process(proc: asyncio.subprocess.Process) -> None:
    """Force-terminate a subprocess and its process group, then wait for reaping."""
    if proc.returncode is None:
        # Kill the process group before reaping proc so the leader PID cannot be reused first.
        kill_process_group(proc)
        try:
            proc.kill()
        except ProcessLookupError:
            pass
        await asyncio.shield(proc.wait())


def last_json_dict(output: bytes | str, *, require_ok: bool = False) -> dict[str, Any] | None:
    """Return the last JSON object line from ``output``, optionally requiring ``ok`` to be truthy."""
    text = output.decode("utf-8", "replace") if isinstance(output, (bytes, bytearray)) else output
    for line in reversed(text.splitlines()):
        stripped = line.strip()
        if not stripped.startswith("{"):
            continue
        try:
            data = json.loads(stripped)
        except ValueError:
            continue
        if isinstance(data, dict) and (not require_ok or data.get("ok")):
            return data
    return None
