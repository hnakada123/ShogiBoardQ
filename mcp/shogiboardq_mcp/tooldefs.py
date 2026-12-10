"""Tool definitions: names, English descriptions, strict JSON Schemas, annotations.

Phase 1 tools (``_tools_cli``) run through ``shogiboardq-cli`` and need no GUI.
Phase 2 tools (``_tools_app``) talk to a running ``ShogiBoardQ --automation`` instance.

Shared schema fragments and registration live in ``_tool_registry``; this module
re-exports the complete tool, resource and metadata catalog as a single entry point.
"""

from __future__ import annotations

import mcp.types as types

from ._tool_registry import (
    ABS_PATH_DESC,
    ANALYSIS_LINE,
    ANALYSIS_STATUS_OUTPUT,
    JOB_ID,
    JOB_START_OUTPUT,
    JOB_STATUS_COMMON,
    KIFU_ANALYSIS_OUTPUT,
    MATE_STATUS_OUTPUT,
    MAX_PV_MOVES,
    QUEUED_NOTE,
    QUEUED_OUTPUT,
    TOOL_SPECS,
    TSUME_STATUS_OUTPUT,
    UNRESTRICTED_TOOLS,
    ToolSpec,
    with_extra_output,
)
from ._tools_app import PHASE2_TOOLS
from ._tools_cli import PHASE1_TOOLS

ALL_TOOLS: list[types.Tool] = PHASE1_TOOLS + PHASE2_TOOLS

RESOURCES: list[types.Resource] = [
    types.Resource(
        uri="shogiboardq://position/current",  # type: ignore[arg-type]
        name="Current position",
        title="Current position (SFEN)",
        description="SFEN of the position shown in the running ShogiBoardQ window.",
        mimeType="text/plain",
    ),
    types.Resource(
        uri="shogiboardq://kifu/current",  # type: ignore[arg-type]
        name="Current kifu",
        title="Current game record (KIF)",
        description="The record shown in the running ShogiBoardQ window, exported as KIF text.",
        mimeType="text/plain",
    ),
    types.Resource(
        uri="shogiboardq://engines",  # type: ignore[arg-type]
        name="Registered engines",
        title="Registered USI engines",
        description="USI engines registered in ShogiBoardQ as JSON.",
        mimeType="application/json",
    ),
]

__all__ = [
    "ABS_PATH_DESC",
    "ALL_TOOLS",
    "ANALYSIS_LINE",
    "ANALYSIS_STATUS_OUTPUT",
    "JOB_ID",
    "JOB_START_OUTPUT",
    "JOB_STATUS_COMMON",
    "KIFU_ANALYSIS_OUTPUT",
    "MATE_STATUS_OUTPUT",
    "MAX_PV_MOVES",
    "PHASE1_TOOLS",
    "PHASE2_TOOLS",
    "QUEUED_NOTE",
    "QUEUED_OUTPUT",
    "RESOURCES",
    "TOOL_SPECS",
    "TSUME_STATUS_OUTPUT",
    "ToolSpec",
    "UNRESTRICTED_TOOLS",
    "with_extra_output",
]
