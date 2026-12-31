"""Argument completions (completion/complete) for Prompts and Resource Templates."""

from __future__ import annotations

import mcp.types as types

from .cli_backend import list_registered_engines, run_cli
from .errors import ToolError
from .jobs import JobManager
from .prompts import (
    COACH_LEVEL_CHOICES,
    COACH_MODE_CHOICES,
    FOCUS_CHOICES,
    OUTPUT_FORMAT_CHOICES,
    PROMPTS_BY_NAME,
    TARGET_MOVES_CHOICES,
)
from .resources import (
    KIFU_RESOURCE_FORMATS,
    TEMPLATE_ENGINE,
    TEMPLATE_JOB,
    TEMPLATE_KIFU_FORMAT,
    TEMPLATE_TOOL_SCHEMA,
)
from .tooldefs import ALL_TOOLS

# MCP specification caps completion values at 100 entries per response.
MAX_COMPLETION_VALUES = 100

_TOOL_NAMES: tuple[str, ...] = tuple(sorted(t.name for t in ALL_TOOLS))


async def _engine_names(*, include_builtin: bool) -> list[str]:
    names: list[str] = []
    if include_builtin:
        names.append("builtin")
    try:
        for entry in await list_registered_engines(runner=run_cli):
            name = entry.get("name")
            if isinstance(name, str) and name and name not in names:
                names.append(name)
    except (ToolError, OSError):
        pass
    return names


def _filter_prefix(candidates: list[str], prefix: str) -> types.Completion:
    needle = prefix.lower()
    matched = [item for item in candidates if item.lower().startswith(needle)]
    total = len(matched)
    values = matched[:MAX_COMPLETION_VALUES]
    return types.Completion(values=values, total=total, has_more=total > MAX_COMPLETION_VALUES)


async def complete_argument(params: types.CompleteRequestParams, *, jobs: JobManager) -> types.CompleteResult:
    """Resolve completion suggestions for a prompt argument or resource template variable."""
    ref = params.ref
    arg_name = params.argument.name
    prefix = params.argument.value or ""
    candidates: list[str] = []

    if isinstance(ref, types.PromptReference):
        if ref.name in PROMPTS_BY_NAME:
            if arg_name == "engine":
                candidates = await _engine_names(include_builtin=(ref.name == "solve_or_verify_tsume"))
            elif arg_name == "output_format":
                candidates = list(OUTPUT_FORMAT_CHOICES)
            elif arg_name == "focus":
                candidates = list(FOCUS_CHOICES)
            elif arg_name == "target_moves":
                candidates = list(TARGET_MOVES_CHOICES)
            elif arg_name == "sfen":
                candidates = ["startpos"]
            elif arg_name == "seconds":
                candidates = ["1", "3", "5", "10", "30"]
            elif arg_name == "multipv":
                candidates = ["1", "2", "3", "5"]
            elif arg_name == "mode" and ref.name == "coach_position":
                candidates = list(COACH_MODE_CHOICES)
            elif arg_name == "level" and ref.name == "coach_position":
                candidates = list(COACH_LEVEL_CHOICES)
    elif isinstance(ref, types.ResourceTemplateReference):
        uri = ref.uri
        if uri == TEMPLATE_KIFU_FORMAT and arg_name == "format":
            candidates = list(KIFU_RESOURCE_FORMATS)
        elif uri == TEMPLATE_JOB and arg_name == "job_id":
            candidates = [j.id for j in jobs.list()]
        elif uri == TEMPLATE_ENGINE and arg_name == "name":
            candidates = await _engine_names(include_builtin=False)
        elif uri == TEMPLATE_TOOL_SCHEMA and arg_name == "name":
            candidates = list(_TOOL_NAMES)

    return types.CompleteResult(completion=_filter_prefix(candidates, prefix))
