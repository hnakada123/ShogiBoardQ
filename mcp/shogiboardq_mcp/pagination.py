"""Cursor-based pagination shared across list endpoints (tools, resources, templates, prompts, tasks)."""

from __future__ import annotations

import base64
import json
import os
from collections.abc import Sequence
from typing import TypeVar

import mcp.types as types
from mcp.shared.exceptions import MCPError

DEFAULT_PAGE_SIZE = 100
MAX_PAGE_SIZE = 1000
_CURSOR_VERSION = 1

T = TypeVar("T")


def page_size() -> int:
    """Return the configured page size (default 100 so small catalogs fit in one page)."""
    raw = os.environ.get("SHOGIBOARDQ_MCP_PAGE_SIZE")
    if not raw:
        return DEFAULT_PAGE_SIZE
    try:
        value = int(raw.strip())
    except ValueError:
        return DEFAULT_PAGE_SIZE
    return max(1, min(MAX_PAGE_SIZE, value))


def encode_cursor(offset: int) -> str:
    """Encode a non-negative offset into an opaque URL-safe cursor string."""
    if offset < 0:
        raise ValueError(f"offset must be non-negative, got {offset}")
    payload = json.dumps({"v": _CURSOR_VERSION, "o": offset}, separators=(",", ":")).encode("ascii")
    return base64.urlsafe_b64encode(payload).decode("ascii").rstrip("=")


def decode_cursor(cursor: str | None) -> int:
    """Decode an opaque cursor back into its non-negative offset.

    Raises MCPError(INVALID_PARAMS) when the cursor is malformed or tampered with.
    """
    if cursor is None:
        return 0
    if not isinstance(cursor, str) or not cursor:
        raise MCPError(types.INVALID_PARAMS, "Invalid pagination cursor")
    try:
        padded = cursor + "=" * (-len(cursor) % 4)
        raw = base64.urlsafe_b64decode(padded.encode("ascii"))
        data = json.loads(raw.decode("ascii"))
    except Exception:
        raise MCPError(types.INVALID_PARAMS, "Invalid pagination cursor") from None
    if not isinstance(data, dict) or data.get("v") != _CURSOR_VERSION:
        raise MCPError(types.INVALID_PARAMS, "Invalid pagination cursor")
    offset = data.get("o")
    if type(offset) is not int or offset < 0:
        raise MCPError(types.INVALID_PARAMS, "Invalid pagination cursor")
    return offset


def paginate(items: Sequence[T], cursor: str | None, *, limit: int | None = None) -> tuple[list[T], str | None]:
    """Slice ``items`` starting at ``cursor`` and return ``(page, next_cursor)``."""
    offset = decode_cursor(cursor)
    size = page_size() if limit is None else max(1, min(MAX_PAGE_SIZE, limit))
    page = list(items[offset : offset + size])
    next_offset = offset + size
    next_cursor = encode_cursor(next_offset) if next_offset < len(items) else None
    return page, next_cursor
