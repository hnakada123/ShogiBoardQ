"""Multi Round-Trip Requests (MRTR / SEP-2322) support over MCP 2026-07-28.

Uses the SDK's ``RequestStateBoundary`` middleware so every ``requestState`` token
is AES-256-GCM sealed, audience-scoped, request-bound, and TTL-limited before
leaving the server and verified before handlers ever see it.
"""

from __future__ import annotations

import json
import os
from collections.abc import Mapping
from dataclasses import dataclass
from typing import Any

import mcp.types as types
from mcp.server.context import ServerRequestContext
from mcp.server.request_state import RequestStateBoundary, RequestStateSecurity
from mcp.shared.exceptions import MCPError
from mcp_types.version import MODERN_PROTOCOL_VERSIONS

from .metadata import SERVER_NAME

DEFAULT_STATE_TTL_SECONDS = 600.0


def build_request_state_boundary() -> RequestStateBoundary:
    """Construct the wire-boundary middleware sealing/unsealing ``requestState``."""
    secret = os.environ.get("SHOGIBOARDQ_MCP_STATE_SECRET")
    if secret is not None and secret != "":
        if len(secret.encode("utf-8")) < 32:
            raise ValueError("SHOGIBOARDQ_MCP_STATE_SECRET must be at least 32 bytes when set")
        security = RequestStateSecurity(keys=[secret], ttl=DEFAULT_STATE_TTL_SECONDS, audience=SERVER_NAME)
    else:
        security = RequestStateSecurity.ephemeral(ttl=DEFAULT_STATE_TTL_SECONDS, audience=SERVER_NAME)
    return RequestStateBoundary(security, default_audience=SERVER_NAME)


def supports_form_elicitation(ctx: ServerRequestContext[Any, Any] | None) -> bool:
    """Return True when the caller is on MCP 2026-07-28+ and advertises form elicitation."""
    if ctx is None or ctx.protocol_version not in MODERN_PROTOCOL_VERSIONS:
        return False
    caps = ctx.session.client_capabilities
    if caps is None or caps.elicitation is None:
        return False
    elicit = caps.elicitation
    # Per MCP spec, an empty `elicitation: {}` object advertises form elicitation;
    # only an explicit url-only declaration (`form is None and url is not None`) disables form mode.
    return elicit.form is not None or elicit.url is None


@dataclass(frozen=True)
class ToolConfirmationDecision:
    """Parsed outcome of a confirmed/declined MRTR tool round-trip."""

    kind: str  # "confirm_overwrite" | "confirm_discard_unsaved"
    confirmed: bool
    reason: str | None = None


def make_overwrite_confirmation(
    tool_name: str,
    output_path: str,
    *,
    path_arg: str = "output_path",
) -> types.InputRequiredResult:
    """Ask the client to confirm overwriting an existing file before repeating a file-writing tool."""
    state = json.dumps(
        {"kind": "confirm_overwrite", "tool": tool_name, "output_path": output_path, "path_arg": path_arg}
    )
    request = types.ElicitRequest(
        params=types.ElicitRequestFormParams(
            mode="form",
            message=f"File already exists: {output_path}. Do you want to overwrite it?",
            requestedSchema={
                "type": "object",
                "properties": {
                    "overwrite": {
                        "type": "boolean",
                        "title": "Overwrite existing file",
                        "description": "Set to true to replace the existing file.",
                        "default": False,
                    }
                },
                "required": ["overwrite"],
            },
        )
    )
    return types.InputRequiredResult(
        requestState=state,
        inputRequests={"confirm": request},
    )


def make_discard_unsaved_confirmation(tool_name: str) -> types.InputRequiredResult:
    """Ask the client to confirm discarding unsaved changes before replacing the board/record."""
    state = json.dumps({"kind": "confirm_discard_unsaved", "tool": tool_name})
    request = types.ElicitRequest(
        params=types.ElicitRequestFormParams(
            mode="form",
            message=(
                f"ShogiBoardQ has unsaved changes in the current game record. "
                f"Discard them to continue {tool_name}?"
            ),
            requestedSchema={
                "type": "object",
                "properties": {
                    "discard_unsaved": {
                        "type": "boolean",
                        "title": "Discard unsaved changes",
                        "description": "Set to true to discard unsaved edits and proceed.",
                        "default": False,
                    }
                },
                "required": ["discard_unsaved"],
            },
        )
    )
    return types.InputRequiredResult(
        requestState=state,
        inputRequests={"confirm": request},
    )


def resolve_tool_confirmation(params: types.CallToolRequestParams) -> ToolConfirmationDecision | None:
    """Inspect a resumed ``tools/call`` round carrying ``requestState`` + ``inputResponses``."""
    if not params.request_state:
        return None
    try:
        state = json.loads(params.request_state)
    except ValueError:
        raise MCPError(types.INVALID_PARAMS, "Invalid requestState payload") from None
    if not isinstance(state, dict):
        raise MCPError(types.INVALID_PARAMS, "Invalid requestState payload")
    kind = state.get("kind")
    if kind not in ("confirm_overwrite", "confirm_discard_unsaved"):
        raise MCPError(types.INVALID_PARAMS, "Unrecognized requestState kind")
    # Defense-in-depth binding check against tool name and target overwrite path (L1)
    if state.get("tool") != params.name:
        raise MCPError(types.INVALID_PARAMS, "requestState tool mismatch")
    if kind == "confirm_overwrite":
        expected_path = state.get("output_path")
        path_arg = state.get("path_arg")
        if not isinstance(path_arg, str) or not path_arg:
            path_arg = "path" if params.name == "save_kifu" else "output_path"
        actual_path = (params.arguments or {}).get(path_arg)
        if not isinstance(expected_path, str) or str(actual_path) != expected_path:
            raise MCPError(types.INVALID_PARAMS, "requestState output_path mismatch")

    responses = params.input_responses or {}
    response = responses.get("confirm")
    if not isinstance(response, types.ElicitResult):
        raise MCPError(types.INVALID_PARAMS, "Missing elicitation response for 'confirm'")

    if response.action != "accept":
        return ToolConfirmationDecision(kind=kind, confirmed=False, reason=f"User {response.action}ed confirmation.")

    content = response.content or {}
    field_name = "overwrite" if kind == "confirm_overwrite" else "discard_unsaved"
    accepted = content.get(field_name) is True
    return ToolConfirmationDecision(
        kind=kind,
        confirmed=accepted,
        reason=None if accepted else f"Confirmation declined ({field_name} was not true).",
    )


def make_prompt_arguments_elicitation(
    prompt: types.Prompt,
    missing_args: list[types.PromptArgument],
) -> types.InputRequiredResult:
    """Ask the client for missing required prompt arguments via MRTR form elicitation."""
    properties: dict[str, Any] = {}
    required: list[str] = []
    for arg in missing_args:
        prop: dict[str, Any] = {
            "type": "string",
            "title": arg.title or arg.name,
        }
        if arg.description:
            prop["description"] = arg.description
        if arg.name == "output_format":
            prop["enum"] = ["kif", "ki2", "csa", "jkf", "usi", "usen", "sfen"]
        properties[arg.name] = prop
        required.append(arg.name)

    state = json.dumps({"kind": "prompt_arguments", "prompt": prompt.name, "missing": required})
    request = types.ElicitRequest(
        params=types.ElicitRequestFormParams(
            mode="form",
            message=f"Provide required argument(s) for prompt '{prompt.name}': {', '.join(required)}.",
            requestedSchema={
                "type": "object",
                "properties": properties,
                "required": required,
            },
        )
    )
    return types.InputRequiredResult(
        requestState=state,
        inputRequests={"arguments": request},
    )


def resolve_prompt_elicitation(
    params: types.GetPromptRequestParams,
    base_arguments: Mapping[str, str] | None,
) -> dict[str, str]:
    """Merge elicited prompt arguments into ``base_arguments`` on a resumed ``prompts/get``."""
    merged = {k: v for k, v in (base_arguments or {}).items() if v is not None}
    if not params.request_state:
        return merged
    try:
        state = json.loads(params.request_state)
    except ValueError:
        raise MCPError(types.INVALID_PARAMS, "Invalid requestState payload") from None
    if not isinstance(state, dict) or state.get("kind") != "prompt_arguments":
        raise MCPError(types.INVALID_PARAMS, "Unrecognized requestState payload")
    if state.get("prompt") != params.name:
        raise MCPError(types.INVALID_PARAMS, "requestState prompt mismatch")

    responses = params.input_responses or {}
    response = responses.get("arguments")
    if not isinstance(response, types.ElicitResult):
        raise MCPError(types.INVALID_PARAMS, "Missing elicitation response for 'arguments'")
    if response.action != "accept":
        raise MCPError(types.INVALID_PARAMS, f"Prompt argument elicitation {response.action}ed by user")
    content = response.content or {}
    for key in state.get("missing", []):
        value = content.get(key)
        if isinstance(value, str) and value.strip():
            merged[key] = value.strip()
    return merged
