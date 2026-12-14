"""python -m shogiboardq_mcp refuses an mcp SDK older than the lower bound of pyproject.toml."""
from __future__ import annotations

import re
from pathlib import Path

import pytest

from shogiboardq_mcp import __main__ as entry

PYPROJECT = Path(__file__).resolve().parents[1] / "pyproject.toml"


@pytest.mark.parametrize("version", ["1.26.0", "2.0.0", "2.1.4", "2", "2.1"])
def test_older_sdk_is_refused(version):
    message = entry.unsupported_mcp_message(version)
    assert message is not None
    assert f"installed: {version}" in message
    assert "2.2 or later" in message
    assert "mcp>=2.2,<3" in message


@pytest.mark.parametrize("version", ["2.2.0", "2.2", "2.3.0", "2.10.1", "3.0.0", None, "unknown"])
def test_supported_or_unreadable_version_is_not_refused(version):
    # A missing package or an unreadable version is left to the SDK import to report.
    assert entry.unsupported_mcp_message(version) is None


def test_main_exits_before_starting_the_server(monkeypatch, capsys):
    monkeypatch.setattr(entry, "_mcp_version", lambda: "2.1.0")
    assert entry.main() == 1
    assert "requires the mcp package 2.2 or later (installed: 2.1.0)" in capsys.readouterr().err


def test_minimum_matches_pyproject():
    # The runtime check and the package metadata name the same lower bound.
    match = re.search(r'"mcp>=(\d+)\.(\d+)(?:\.\d+)?,<3"', PYPROJECT.read_text(encoding="utf-8"))
    assert match is not None
    assert (int(match.group(1)), int(match.group(2))) == entry.MINIMUM_MCP_VERSION
