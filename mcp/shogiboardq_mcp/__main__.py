"""Entry point: ``python -m shogiboardq_mcp`` starts the stdio or localhost Streamable HTTP MCP server."""

from __future__ import annotations

import argparse
import asyncio
import importlib.metadata
import logging
import os
import re
import sys

# The oldest mcp SDK the server runs with: the lower bound of pyproject.toml (mcp>=2.2.0,<3).
# 2.0 and 2.1 have known vulnerabilities (security audit 2026-12-10, L14). The check matters when the
# server runs from the repository through PYTHONPATH with an mcp installed separately; pip install -e mcp
# already enforces the bound.
MINIMUM_MCP_VERSION = (2, 2)


def _mcp_version() -> str | None:
    try:
        return importlib.metadata.version("mcp")
    except importlib.metadata.PackageNotFoundError:
        return None


def unsupported_mcp_message(version: str | None) -> str | None:
    """The message to exit with when the installed mcp is older than MINIMUM_MCP_VERSION, else None.

    A version whose first numbers cannot be read (or a missing package) is not refused here:
    importing the SDK reports it.
    """
    if version is None:
        return None
    match = re.match(r"(\d+)(?:\.(\d+))?", version)
    if match is None:
        return None
    installed = (int(match.group(1)), int(match.group(2) or 0))
    if installed >= MINIMUM_MCP_VERSION:
        return None
    required = ".".join(map(str, MINIMUM_MCP_VERSION))
    return (f"shogiboardq-mcp requires the mcp package {required} or later (installed: {version}). "
            f"Install it with: pip install -U 'mcp>={required},<3'")


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="shogiboardq-mcp",
        description="ShogiBoardQ Model Context Protocol server (stdio or localhost Streamable HTTP).",
    )
    parser.add_argument(
        "--transport",
        choices=("stdio", "streamable-http"),
        default=os.environ.get("SHOGIBOARDQ_MCP_TRANSPORT", "stdio"),
        help="Transport mode (default: stdio, or SHOGIBOARDQ_MCP_TRANSPORT).",
    )
    parser.add_argument(
        "--host",
        default=os.environ.get("SHOGIBOARDQ_MCP_HTTP_HOST", "127.0.0.1"),
        help="Loopback bind host for streamable-http (127.0.0.1, localhost, or ::1).",
    )
    parser.add_argument(
        "--port",
        type=int,
        default=int(os.environ.get("SHOGIBOARDQ_MCP_HTTP_PORT", "8765")),
        help="Bind port for streamable-http (default: 8765).",
    )
    parser.add_argument(
        "--path",
        default=os.environ.get("SHOGIBOARDQ_MCP_HTTP_PATH", "/mcp"),
        help="HTTP endpoint path for streamable-http (default: /mcp).",
    )
    parser.add_argument(
        "--stateless-http",
        action="store_true",
        default=os.environ.get("SHOGIBOARDQ_MCP_STATELESS_HTTP") == "1",
        help="Run Streamable HTTP in stateless mode (no server-side session storage).",
    )
    parser.add_argument(
        "--json-response",
        action="store_true",
        default=os.environ.get("SHOGIBOARDQ_MCP_JSON_RESPONSE") == "1",
        help="Prefer application/json responses over SSE streams in Streamable HTTP.",
    )
    parser.add_argument(
        "--generate-token",
        action="store_true",
        help="Generate an ephemeral Bearer token for streamable-http when SHOGIBOARDQ_MCP_HTTP_TOKEN is unset.",
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    level = logging.DEBUG if os.environ.get("SHOGIBOARDQ_MCP_DEBUG") else logging.WARNING
    # stdout is reserved for the MCP stdio transport; all logging goes to stderr.
    logging.basicConfig(level=level, stream=sys.stderr, format="%(levelname)s %(name)s: %(message)s")
    message = unsupported_mcp_message(_mcp_version())
    if message is not None:
        print(message, file=sys.stderr)
        return 1

    args = build_arg_parser().parse_args(argv)
    if args.transport == "streamable-http":
        from .http_transport import HttpTransportConfig, resolve_http_token, run_streamable_http

        try:
            token, generated = resolve_http_token(generate=args.generate_token)
            config = HttpTransportConfig(
                host=args.host,
                port=args.port,
                path=args.path,
                token=token,
                stateless_http=args.stateless_http,
                json_response=args.json_response,
                issuer_url=os.environ.get("SHOGIBOARDQ_MCP_HTTP_ISSUER_URL") or None,
            )
            config.validate()
        except ValueError as exc:
            print(f"Error: {exc}", file=sys.stderr)
            return 2
        try:
            asyncio.run(run_streamable_http(config, generated_token=generated))
        except KeyboardInterrupt:
            return 130
        return 0

    from .server import run

    try:
        asyncio.run(run())
    except KeyboardInterrupt:
        return 130
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
