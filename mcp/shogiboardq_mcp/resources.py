"""Static MCP resources and RFC 6570 resource templates."""

from __future__ import annotations

import json

import mcp.types as types
from mcp.shared.exceptions import MCPError
from mcp.shared.uri_template import UriTemplate

from . import formatting as fmt
from .app_client import AppClient
from .cli_backend import list_registered_engines, run_cli
from .errors import ToolError
from .jobs import JobManager
from .metadata import RESOURCE_ICON
from ._tool_registry import TOOL_SPECS

RESOURCE_NOT_FOUND_CODE = -32002

KIFU_RESOURCE_FORMATS: tuple[str, ...] = ("kif", "ki2", "csa", "jkf", "usi", "usen")

_READ_ANNOTATIONS = types.Annotations(audience=["user", "assistant"])

RESOURCES: list[types.Resource] = [
    types.Resource(
        uri="shogiboardq://position/current",  # type: ignore[arg-type]
        name="Current position",
        title="Current position (SFEN)",
        description="SFEN of the position shown in the running ShogiBoardQ window.",
        mimeType="text/plain",
        icons=[RESOURCE_ICON],
        annotations=_READ_ANNOTATIONS,
    ),
    types.Resource(
        uri="shogiboardq://kifu/current",  # type: ignore[arg-type]
        name="Current kifu",
        title="Current game record (KIF)",
        description="The record shown in the running ShogiBoardQ window, exported as KIF text.",
        mimeType="text/plain",
        icons=[RESOURCE_ICON],
        annotations=_READ_ANNOTATIONS,
    ),
    types.Resource(
        uri="shogiboardq://engines",  # type: ignore[arg-type]
        name="Registered engines",
        title="Registered USI engines",
        description="USI engines registered in ShogiBoardQ as JSON.",
        mimeType="application/json",
        icons=[RESOURCE_ICON],
        annotations=_READ_ANNOTATIONS,
    ),
    types.Resource(
        uri="shogiboardq://coaching/current",  # type: ignore[arg-type]
        name="Current coaching context",
        title="Current coaching dialog context (JSON)",
        description="Position, revealed hint, or verified move lesson shown in the ShogiBoardQ coaching dialog.",
        mimeType="application/json",
        icons=[RESOURCE_ICON],
        annotations=_READ_ANNOTATIONS,
    ),
]

TEMPLATE_KIFU_FORMAT = "shogiboardq://kifu/current/{format}"
TEMPLATE_JOB = "shogiboardq://jobs/{job_id}"
TEMPLATE_ENGINE = "shogiboardq://engines/{name}"
TEMPLATE_TOOL_SCHEMA = "shogiboardq://tools/{name}/schema"

RESOURCE_TEMPLATES: list[types.ResourceTemplate] = [
    types.ResourceTemplate(
        uriTemplate=TEMPLATE_KIFU_FORMAT,
        name="Current kifu in format",
        title="Current game record by format",
        description=(
            "Export the game record shown in the running ShogiBoardQ window in the requested format "
            "(kif, ki2, csa, jkf, usi, or usen)."
        ),
        mimeType="text/plain",
        icons=[RESOURCE_ICON],
        annotations=_READ_ANNOTATIONS,
    ),
    types.ResourceTemplate(
        uriTemplate=TEMPLATE_JOB,
        name="Job status",
        title="Background job status (JSON)",
        description="Current state, progress summary, and latest result of an active or retained MCP job.",
        mimeType="application/json",
        icons=[RESOURCE_ICON],
        annotations=_READ_ANNOTATIONS,
    ),
    types.ResourceTemplate(
        uriTemplate=TEMPLATE_ENGINE,
        name="Registered engine details",
        title="Registered USI engine by name (JSON)",
        description="Metadata for a single registered USI engine (executable path is omitted in restricted mode).",
        mimeType="application/json",
        icons=[RESOURCE_ICON],
        annotations=_READ_ANNOTATIONS,
    ),
    types.ResourceTemplate(
        uriTemplate=TEMPLATE_TOOL_SCHEMA,
        name="Tool JSON Schema",
        title="Tool input/output schema (JSON)",
        description="JSON Schema (2020-12) definition and annotations for a single ShogiBoardQ MCP tool.",
        mimeType="application/json",
        icons=[RESOURCE_ICON],
        annotations=_READ_ANNOTATIONS,
    ),
]

_PARSED_KIFU_FORMAT = UriTemplate.parse(TEMPLATE_KIFU_FORMAT)
_PARSED_JOB = UriTemplate.parse(TEMPLATE_JOB)
_PARSED_ENGINE = UriTemplate.parse(TEMPLATE_ENGINE)
_PARSED_TOOL_SCHEMA = UriTemplate.parse(TEMPLATE_TOOL_SCHEMA)

STATIC_RESOURCE_URIS: frozenset[str] = frozenset({
    "shogiboardq://position/current",
    "shogiboardq://kifu/current",
    "shogiboardq://engines",
    "shogiboardq://coaching/current",
})
MAX_JOB_RESOURCE_BYTES = 65536
_JOB_FREE_TEXT_BUDGET = 8000


def is_known_resource_uri(uri: str) -> bool:
    """Return True if ``uri`` matches a known static resource or resource template."""
    if uri in STATIC_RESOURCE_URIS:
        return True
    matched_fmt = _PARSED_KIFU_FORMAT.match(uri)
    if matched_fmt is not None:
        return str(matched_fmt["format"]).strip().lower() in KIFU_RESOURCE_FORMATS
    for tmpl, key in (
        (_PARSED_JOB, "job_id"),
        (_PARSED_ENGINE, "name"),
        (_PARSED_TOOL_SCHEMA, "name"),
    ):
        matched = tmpl.match(uri)
        if matched is not None and str(matched[key]).strip():
            return True
    return False


def _serialize_job_resource(job) -> str:
    status = dict(job.status_base())
    if isinstance(status.get("error"), str):
        status["error"] = fmt.sanitize_error_message(job.error_code or "job_failed", status["error"])
    status, status_cut = fmt.cap_free_text(status, _JOB_FREE_TEXT_BUDGET)
    capped_result, result_cut = fmt.cap_free_text(job.result, _JOB_FREE_TEXT_BUDGET)
    truncated = status_cut or result_cut
    payload: dict = {
        **status,
        "has_result": job.result is not None,
        "result": capped_result,
    }
    if truncated:
        payload["truncated"] = True
    encoded = json.dumps(payload, ensure_ascii=False, indent=2)
    if len(encoded.encode("utf-8")) <= MAX_JOB_RESOURCE_BYTES:
        return encoded
    # Enforce hard 64 KiB cap on job resource payload (M2)
    payload["result"] = None
    payload["truncated"] = True
    payload["result_truncated"] = True
    payload["result_size_bytes"] = len(encoded.encode("utf-8"))
    fallback = json.dumps(payload, ensure_ascii=False, indent=2)
    if len(fallback.encode("utf-8")) <= MAX_JOB_RESOURCE_BYTES:
        return fallback
    minimal = {
        "job_id": status.get("job_id", ""),
        "kind": status.get("kind", ""),
        "state": status.get("state", ""),
        "has_result": job.result is not None,
        "truncated": True,
        "result_truncated": True,
    }
    return json.dumps(minimal, ensure_ascii=False, indent=2)


async def _engines_list() -> list[dict]:
    return await list_registered_engines(runner=run_cli)


async def read_text_resource(uri: str, *, client: AppClient, jobs: JobManager) -> tuple[str, str]:
    """Read a static resource or RFC 6570 resource template, returning ``(text, mime_type)``."""
    try:
        if uri == "shogiboardq://position/current":
            pos = await client.call("position.get")
            return str(pos.get("sfen", "")), "text/plain"
        if uri == "shogiboardq://kifu/current":
            result = await client.call("kifu.get", {"format": "kif", "max_moves": 2000})
            shown, _ = fmt.truncate_text(str(result.get("text", "")), 30000)
            return fmt.untrusted(shown), "text/plain"
        if uri == "shogiboardq://engines":
            return json.dumps(await _engines_list(), ensure_ascii=False, indent=2), "application/json"
        if uri == "shogiboardq://coaching/current":
            ctx = await client.call("coach.context")
            return json.dumps(ctx, ensure_ascii=False, indent=2), "application/json"

        matched = _PARSED_KIFU_FORMAT.match(uri)
        if matched is not None:
            fmt_name = str(matched["format"]).strip().lower()
            if fmt_name not in KIFU_RESOURCE_FORMATS:
                raise MCPError(
                    types.INVALID_PARAMS,
                    f"Unsupported kifu resource format {fmt_name!r}; expected one of {', '.join(KIFU_RESOURCE_FORMATS)}",
                )
            result = await client.call("kifu.get", {"format": fmt_name, "max_moves": 2000})
            shown, _ = fmt.truncate_text(str(result.get("text", "")), 30000)
            # All formats (including jkf) are wrapped in <untrusted-data> tags, so serve as text/plain (L1)
            return fmt.untrusted(shown), "text/plain"

        matched = _PARSED_JOB.match(uri)
        if matched is not None:
            job_id = str(matched["job_id"])
            try:
                job = jobs.get(job_id)
            except ToolError as exc:
                raise MCPError(RESOURCE_NOT_FOUND_CODE, exc.message, data={"uri": uri}) from exc
            return _serialize_job_resource(job), "application/json"

        matched = _PARSED_ENGINE.match(uri)
        if matched is not None:
            engine_name = str(matched["name"])
            for engine in await _engines_list():
                if engine.get("name") == engine_name:
                    return json.dumps(engine, ensure_ascii=False, indent=2), "application/json"
            raise MCPError(RESOURCE_NOT_FOUND_CODE, f"Unknown engine: {engine_name!r}", data={"uri": uri})

        matched = _PARSED_TOOL_SCHEMA.match(uri)
        if matched is not None:
            tool_name = str(matched["name"])
            spec = TOOL_SPECS.get(tool_name)
            if spec is None:
                raise MCPError(RESOURCE_NOT_FOUND_CODE, f"Unknown tool: {tool_name!r}", data={"uri": uri})
            tool = spec.tool
            payload = {
                "name": tool.name,
                "title": tool.title,
                "description": tool.description,
                "inputSchema": tool.input_schema,
                "outputSchema": tool.output_schema,
                "annotations": tool.annotations.model_dump(by_alias=True, exclude_none=True) if tool.annotations else None,
            }
            return json.dumps(payload, ensure_ascii=False, indent=2), "application/json"
    except ToolError as exc:
        shown = fmt.sanitize_error_message(exc.code, exc.message)
        if exc.data and exc.data.get("hint"):
            shown = f"{shown} (Hint: {exc.data['hint']})"
        raise MCPError(types.INTERNAL_ERROR, f"{exc.code}: {shown}") from exc

    raise MCPError(RESOURCE_NOT_FOUND_CODE, f"Unknown resource: {uri}", data={"uri": uri})
