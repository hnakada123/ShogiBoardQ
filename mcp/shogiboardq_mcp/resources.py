"""Static MCP resources and RFC 6570 resource templates."""

from __future__ import annotations

import json
import os

import mcp.types as types
from mcp.shared.exceptions import MCPError
from mcp.shared.uri_template import UriTemplate

from . import formatting as fmt
from .app_client import AppClient
from .cli_backend import run_cli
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


async def _engines_list() -> list[dict]:
    result = await run_cli(["list-engines"])
    raw_engines = result.get("engines", [])
    unrestricted = os.environ.get("SHOGIBOARDQ_ALLOW_UNRESTRICTED_UI") == "1"
    return raw_engines if unrestricted else [{k: v for k, v in e.items() if k != "path"} for e in raw_engines]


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
            mime = "application/json" if fmt_name == "jkf" else "text/plain"
            return fmt.untrusted(shown), mime

        matched = _PARSED_JOB.match(uri)
        if matched is not None:
            job_id = str(matched["job_id"])
            try:
                job = jobs.get(job_id)
            except ToolError as exc:
                raise MCPError(RESOURCE_NOT_FOUND_CODE, exc.message, data={"uri": uri}) from exc
            payload = {
                **job.status_base(),
                "has_result": job.result is not None,
                "result": job.result,
            }
            return json.dumps(payload, ensure_ascii=False, indent=2), "application/json"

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
        raise MCPError(types.INTERNAL_ERROR, f"{exc.code}: {exc.message}") from exc

    raise MCPError(RESOURCE_NOT_FOUND_CODE, f"Unknown resource: {uri}", data={"uri": uri})
