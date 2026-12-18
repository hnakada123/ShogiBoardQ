"""Server metadata, self-contained SVG icons, and cache hints (MCP 2026-07-28)."""

from __future__ import annotations

import base64

import mcp.types as types
from mcp.server.caching import CacheableMethod, CacheHint

SERVER_NAME = "shogiboardq"
SERVER_TITLE = "ShogiBoardQ"
SERVER_DESCRIPTION = (
    "Model Context Protocol server for ShogiBoardQ: shogi game record conversion, SFEN validation, "
    "USI engine analysis, tsume shogi search/generation/verification, board image rendering, and GUI automation."
)
SERVER_WEBSITE_URL = "https://github.com/hnakada123/ShogiBoardQ"


def _svg_icon(svg: str) -> types.Icon:
    encoded = base64.b64encode(svg.encode("utf-8")).decode("ascii")
    return types.Icon(
        src=f"data:image/svg+xml;base64,{encoded}",
        mime_type="image/svg+xml",
        sizes=["any"],
    )


# Shogi piece silhouette (pentagon with warm wood fill and dark stroke), readable on light and dark themes.
APP_ICON = _svg_icon(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64">'
    '<polygon points="32,6 52,18 56,56 8,56 12,18" fill="#e6c48c" stroke="#3b2611" stroke-width="3" stroke-linejoin="round"/>'
    '<text x="32" y="45" text-anchor="middle" font-size="26" font-weight="bold" fill="#2a190a" font-family="serif">玉</text>'
    '</svg>'
)

TOOL_CLI_ICON = _svg_icon(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64">'
    '<rect x="8" y="8" width="48" height="48" rx="6" fill="#e6c48c" stroke="#3b2611" stroke-width="3"/>'
    '<path d="M24 8v48M40 8v48M8 24h48M8 40h48" stroke="#5b3d1e" stroke-width="2"/>'
    '</svg>'
)

TOOL_APP_ICON = _svg_icon(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64">'
    '<rect x="6" y="10" width="52" height="44" rx="6" fill="#f3efe8" stroke="#3b2611" stroke-width="3"/>'
    '<rect x="6" y="10" width="52" height="12" rx="4" fill="#d3a663" stroke="#3b2611" stroke-width="3"/>'
    '<circle cx="15" cy="16" r="2.2" fill="#3b2611"/>'
    '<circle cx="23" cy="16" r="2.2" fill="#3b2611"/>'
    '</svg>'
)

RESOURCE_ICON = _svg_icon(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64">'
    '<path d="M16 8h22l12 12v36H16z" fill="#f6f0e4" stroke="#3b2611" stroke-width="3" stroke-linejoin="round"/>'
    '<path d="M38 8v12h12" fill="none" stroke="#3b2611" stroke-width="3" stroke-linejoin="round"/>'
    '<path d="M22 30h20M22 39h20M22 48h13" stroke="#5b3d1e" stroke-width="2.5" stroke-linecap="round"/>'
    '</svg>'
)

PROMPT_ICON = _svg_icon(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64">'
    '<path d="M10 12h44v32H26l-10 10V44H10z" fill="#efe2c6" stroke="#3b2611" stroke-width="3" stroke-linejoin="round"/>'
    '<path d="M20 24h24M20 33h16" stroke="#3b2611" stroke-width="3" stroke-linecap="round"/>'
    '</svg>'
)

SERVER_ICONS: list[types.Icon] = [APP_ICON]

# Explicit freshness hints for MCP 2026-07-28 cacheable methods (SEP-2549).
# Lists of tools/prompts/templates are static per server process; live app resources are read fresh.
CACHE_HINTS: dict[CacheableMethod, CacheHint] = {
    "server/discover": CacheHint(ttl_ms=300_000, scope="private"),
    "tools/list": CacheHint(ttl_ms=300_000, scope="private"),
    "prompts/list": CacheHint(ttl_ms=300_000, scope="private"),
    "resources/list": CacheHint(ttl_ms=60_000, scope="private"),
    "resources/templates/list": CacheHint(ttl_ms=300_000, scope="private"),
    "resources/read": CacheHint(ttl_ms=0, scope="private"),
}
