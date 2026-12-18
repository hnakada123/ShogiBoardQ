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
from .prompts import PROMPTS
from .resources import RESOURCE_TEMPLATES, RESOURCES

ALL_TOOLS: list[types.Tool] = PHASE1_TOOLS + PHASE2_TOOLS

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
    "PROMPTS",
    "QUEUED_NOTE",
    "QUEUED_OUTPUT",
    "RESOURCES",
    "RESOURCE_TEMPLATES",
    "TOOL_SPECS",
    "TSUME_STATUS_OUTPUT",
    "ToolSpec",
    "UNRESTRICTED_TOOLS",
    "with_extra_output",
]
