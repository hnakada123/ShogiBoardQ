"""Automation endpoint and socket discovery for a running ShogiBoardQ."""

from __future__ import annotations

import json
import os
import stat
from pathlib import Path

from .environment import environment
from .errors import ToolError

_MAX_ENDPOINT_BYTES = 65536


def endpoint_file() -> Path:
    """The endpoint file a running ShogiBoardQ writes next to its settings (from shogiboardq-cli environment)."""
    return Path(environment()["endpoint_file"])


def read_endpoint() -> dict | None:
    try:
        ep = endpoint_file()
        if hasattr(os, "O_NOFOLLOW") and hasattr(os, "getuid"):
            flags = os.O_RDONLY | os.O_NOFOLLOW | getattr(os, "O_NONBLOCK", 0) | getattr(os, "O_CLOEXEC", 0)
            fd = os.open(ep, flags)
            try:
                st = os.fstat(fd)
                if not stat.S_ISREG(st.st_mode) or st.st_uid != os.getuid() or st.st_size > _MAX_ENDPOINT_BYTES:
                    return None
                raw = os.read(fd, _MAX_ENDPOINT_BYTES + 1)
            finally:
                os.close(fd)
            if len(raw) > _MAX_ENDPOINT_BYTES:
                return None
            data = json.loads(raw.decode("utf-8"))
        else:
            if ep.is_symlink() or not ep.is_file() or ep.stat().st_size > _MAX_ENDPOINT_BYTES:
                return None
            with ep.open("r", encoding="utf-8") as fh:
                raw_text = fh.read(_MAX_ENDPOINT_BYTES + 1)
            if len(raw_text) > _MAX_ENDPOINT_BYTES:
                return None
            data = json.loads(raw_text)
    except (OSError, ValueError, ToolError):
        return None
    return data if isinstance(data, dict) else None


def default_socket_path() -> str:
    env = os.environ.get("SHOGIBOARDQ_AUTOMATION_SOCKET")
    if env:
        return env
    return str(environment()["socket_path"])


__all__ = [
    "_MAX_ENDPOINT_BYTES",
    "default_socket_path",
    "endpoint_file",
    "read_endpoint",
]
