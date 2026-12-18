"""Shared MCP tool registry, metadata and common JSON Schema fragments."""

from __future__ import annotations

from collections.abc import Iterable
from dataclasses import dataclass
from typing import Any

import mcp.types as types

from . import specs
from .metadata import TOOL_APP_ICON, TOOL_CLI_ICON

# Descriptions in specs.json name automation methods and CLI commands; tools show MCP tool names instead.
_OPERATION_TOOL_NAMES = {
    "widget.text": "get_widget_text",
    "widget.click": "click_widget",
    "widget.setValue": "set_widget_value",
    "menu.items": "list_menu_actions",
    "action.list": "list_actions",
    "list-engines": "list_engines",
}


@dataclass(frozen=True)
class ToolSpec:
    """Metadata attached to each MCP tool so handlers and tests avoid duplicating bindings."""

    tool: types.Tool
    op_kind: str | None = None
    op_name: str | None = None
    dropped: frozenset[str] = frozenset()
    unrestricted: bool = False
    queued: bool = False
    proxy_template: str | None = None  # Format string (or "json") for pass-through automation tools.


def _spec(kind: str, name: str, **changes: Any) -> dict[str, Any]:
    """Input schema of the CLI command (kind "command") or automation method (kind "method") a tool calls."""
    schema = specs.schema(kind, name, **changes)
    for prop in schema["properties"].values():
        if "description" in prop:
            for operation, tool in _OPERATION_TOOL_NAMES.items():
                prop["description"] = prop["description"].replace(operation, tool)
    return schema


JOB_ID = {"type": "string", "minLength": 1, "description": "Job id returned by the tool that started the job."}
ABS_PATH_DESC = "Absolute path inside an allowed directory (default: ~/ShogiBoardQ-MCP)."
MAX_PV_MOVES = {
    "type": "integer",
    "minimum": 1,
    "maximum": 200,
    "default": 12,
    "description": "Maximum number of moves returned per principal variation.",
}

JOB_START_OUTPUT = {
    "type": "object",
    "properties": {
        "job_id": {"type": "string"},
        "state": {"type": "string", "enum": ["running", "finished", "failed", "stopping", "stopped"]},
        "engine": {"type": "string"},
    },
    "required": ["job_id", "state"],
}

ANALYSIS_LINE = {
    "type": "object",
    "properties": {
        "multipv": {"type": "integer"},
        "depth": {"type": "integer"},
        "seldepth": {"type": "integer"},
        "score_cp": {"type": "integer", "description": "Evaluation in centipawns from the side to move."},
        "score_mate": {"type": "integer", "description": "Mate in N plies from the side to move (negative: getting mated)."},
        "bound": {"type": "string", "enum": ["lower", "upper"]},
        "nodes": {"type": "number"},
        "nps": {"type": "number"},
        "time_ms": {"type": "number"},
        "pv": {"type": "array", "items": {"type": "string"}, "description": "Principal variation in USI moves."},
        "pv_text": {"type": "string"},
    },
}

JOB_STATUS_COMMON = {
    "job_id": {"type": "string"},
    "kind": {"type": "string"},
    "state": {"type": "string", "enum": ["running", "finished", "failed", "stopping", "stopped"]},
    "elapsed_ms": {"type": "integer"},
    "error": {"type": "string"},
    "error_code": {"type": "string"},
}

ANALYSIS_STATUS_OUTPUT = {
    "type": "object",
    "properties": {
        **JOB_STATUS_COMMON,
        "engine": {"type": "string"},
        "sfen": {"type": "string"},
        "depth": {"type": "integer"},
        "nodes": {"type": "number"},
        "nps": {"type": "number"},
        "lines": {"type": "array", "items": ANALYSIS_LINE},
        "bestmove": {"type": "string"},
        "ponder": {"type": "string"},
        "partial": {"type": "boolean", "description": "True when the job is still running and lines are provisional."},
    },
    "required": ["job_id", "state", "elapsed_ms", "lines"],
}

MATE_STATUS_OUTPUT = {
    "type": "object",
    "properties": {
        **JOB_STATUS_COMMON,
        "engine": {"type": "string"},
        "sfen": {"type": "string"},
        "status": {"type": "string", "enum": ["mate", "nomate", "unknown", "notimplemented"]},
        "pv": {"type": "array", "items": {"type": "string"}},
        "plies": {"type": "integer"},
    },
    "required": ["job_id", "state", "elapsed_ms"],
}

TSUME_STATUS_OUTPUT = {
    "type": "object",
    "properties": {
        **JOB_STATUS_COMMON,
        "engine": {"type": "string"},
        "target_moves": {"type": "integer"},
        "generated": {"type": "integer", "description": "Random candidates generated so far (including screened-out ones)."},
        "found": {"type": "integer"},
        "rejected": {"type": "integer", "description": "Candidates rejected by the uniqueness check."},
        "inconclusive": {"type": "integer"},
        "stopped": {"type": "boolean"},
        "positions_dropped": {"type": "integer", "description": "Number of positions dropped after exceeding the in-memory cap."},
        "positions": {
            "type": "array",
            "items": {
                "type": "object",
                "properties": {
                    "index": {"type": "integer"},
                    "sfen": {"type": "string"},
                    "pv": {"type": "array", "items": {"type": "string"}},
                },
                "required": ["sfen", "pv"],
            },
        },
    },
    "required": ["job_id", "state", "elapsed_ms", "found", "positions"],
}

KIFU_ANALYSIS_OUTPUT = {
    "type": "object",
    "properties": {
        **JOB_STATUS_COMMON,
        "engine": {"type": "string"},
        "seconds_per_position": {"type": "integer"},
        "multipv": {"type": "integer"},
        "from_ply": {"type": "integer"},
        "to_ply": {"type": "integer"},
        "has_branches": {"type": "boolean"},
        "warnings": {"type": "array", "items": {"type": "string"}},
        "current_ply": {"type": ["integer", "null"]},
        "completed": {"type": "integer"},
        "total_positions": {"type": "integer"},
        "positions_dropped": {"type": "integer"},
        "positions": {"type": "array", "items": {"type": "object"}},
        "partial": {"type": "boolean"},
        "truncated": {"type": "boolean"},
        "offset": {"type": "integer"},
        "next_offset": {"type": "integer"},
    },
    "required": ["job_id", "state", "completed", "positions", "partial", "truncated", "next_offset"],
}

# Output of tools whose operation the application performs after answering (AppClient.call_queued).
QUEUED_OUTPUT = {
    "interaction": {"type": "integer", "description": "Number of the queued operation in the application."},
    "state": {
        "type": "string",
        "enum": ["pending", "running", "done"],
        "description": "done: performed; running: it opened a modal dialog that is still open; "
                       "pending: not run yet within the wait.",
    },
}
QUEUED_NOTE = (" The tool waits until the queued operation has run: a failure at run time (the target became "
               "hidden, disabled, blocked by a dialog or was closed) is returned as an error.")

# Single source of truth for all declared tool metadata.
TOOL_SPECS: dict[str, ToolSpec] = {}
# Generic GUI control tools: refused unless SHOGIBOARDQ_ALLOW_UNRESTRICTED_UI=1 (checked in server.dispatch_tool).
UNRESTRICTED_TOOLS: set[str] = set()


def with_extra_output(schema: dict[str, Any] | None, extra_props: dict[str, dict[str, Any]]) -> dict[str, Any]:
    """Return a copy of ``schema`` with MCP-added output properties merged in."""
    base = schema or {"type": "object", "properties": {}}
    return {**base, "properties": {**base["properties"], **extra_props}}


def register_tool(
    name: str,
    title: str,
    description: str,
    input_schema: dict[str, Any] | None = None,
    output_schema: dict[str, Any] | None = None,
    *,
    op: tuple[str, str] | None = None,
    drop: Iterable[str] = (),
    override: dict[str, dict[str, Any]] | None = None,
    extra: dict[str, dict[str, Any]] | None = None,
    schema_extra: dict[str, Any] | None = None,
    output_extra: dict[str, dict[str, Any]] | None = None,
    read_only: bool | None = None,
    destructive: bool = False,
    idempotent: bool = False,
    open_world: bool = False,
    unrestricted: bool | None = None,
    queued: bool | None = None,
    proxy_template: str | None = None,
    icons: list[types.Icon] | None = None,
    task_support: str | None = "optional",
) -> types.Tool:
    dropped = frozenset(drop)
    meta: dict[str, Any] = {}
    if op is not None:
        if input_schema is not None:
            raise ValueError(f"{name}: specify either op or input_schema, not both")
        schema = _spec(op[0], op[1], drop=dropped, override=override, extra=extra)
        if schema_extra:
            schema = {**schema, **schema_extra}
        if output_schema is None:
            output_schema = specs.output_schema(op[0], op[1])
        meta = specs.metadata(op[0], op[1])
    else:
        schema = dict(input_schema or {"properties": {}})

    eff_read_only = bool(meta.get("read_only", False)) if read_only is None else read_only
    eff_unrestricted = bool(meta.get("unrestricted", False)) if unrestricted is None else unrestricted
    eff_queued = bool(meta.get("queued", False)) if queued is None else queued

    if eff_unrestricted:
        UNRESTRICTED_TOOLS.add(name)
    schema.setdefault("type", "object")
    schema.setdefault("additionalProperties", False)
    if output_extra:
        output_schema = with_extra_output(output_schema, output_extra)
    if eff_queued:
        # The application answers before it performs a UI operation; AppClient.call_queued then waits for it.
        output_schema = with_extra_output(output_schema, QUEUED_OUTPUT)
        description += QUEUED_NOTE
    default_icon = TOOL_APP_ICON if (op is not None and op[0] == "method") else TOOL_CLI_ICON
    tool = types.Tool(
        name=name,
        title=title,
        description=description,
        inputSchema=schema,
        outputSchema=output_schema,
        execution=types.ToolExecution(task_support=task_support) if task_support else None,  # type: ignore[arg-type]
        icons=icons if icons is not None else [default_icon],
        annotations=types.ToolAnnotations(
            title=title,
            readOnlyHint=eff_read_only,
            destructiveHint=destructive,
            idempotentHint=idempotent,
            openWorldHint=open_world,
        ),
    )
    TOOL_SPECS[name] = ToolSpec(
        tool=tool,
        op_kind=op[0] if op is not None else None,
        op_name=op[1] if op is not None else None,
        dropped=dropped,
        unrestricted=eff_unrestricted,
        queued=eff_queued,
        proxy_template=proxy_template,
    )
    return tool
