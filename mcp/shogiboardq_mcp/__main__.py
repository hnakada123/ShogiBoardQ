"""Entry point: ``python -m shogiboardq_mcp`` starts the stdio MCP server."""

from __future__ import annotations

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


def main() -> int:
    level = logging.DEBUG if os.environ.get("SHOGIBOARDQ_MCP_DEBUG") else logging.WARNING
    # stdout is reserved for the MCP transport; all logging goes to stderr.
    logging.basicConfig(level=level, stream=sys.stderr, format="%(levelname)s %(name)s: %(message)s")
    message = unsupported_mcp_message(_mcp_version())
    if message is not None:
        print(message, file=sys.stderr)
        return 1
    from .server import run

    try:
        asyncio.run(run())
    except KeyboardInterrupt:
        return 130
    return 0


if __name__ == "__main__":
    sys.exit(main())
