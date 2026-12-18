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


def test_build_arg_parser_reads_env_defaults(monkeypatch):
    monkeypatch.setenv("SHOGIBOARDQ_MCP_HTTP_HOST", "localhost")
    monkeypatch.setenv("SHOGIBOARDQ_MCP_HTTP_PATH", "/custom-mcp")
    monkeypatch.setenv("SHOGIBOARDQ_MCP_STATELESS_HTTP", "1")
    monkeypatch.setenv("SHOGIBOARDQ_MCP_JSON_RESPONSE", "1")
    parsed = entry.build_arg_parser().parse_args([])
    assert parsed.host == "localhost"
    assert parsed.path == "/custom-mcp"
    assert parsed.stateless_http is True
    assert parsed.json_response is True


def test_main_rejects_invalid_transport_and_http_env(monkeypatch, capsys):
    monkeypatch.setattr(entry, "_mcp_version", lambda: "2.2.0")
    monkeypatch.setenv("SHOGIBOARDQ_MCP_TRANSPORT", "websocket")
    assert entry.main([]) == 2
    assert "SHOGIBOARDQ_MCP_TRANSPORT" in capsys.readouterr().err

    monkeypatch.setenv("SHOGIBOARDQ_MCP_TRANSPORT", "streamable-http")
    monkeypatch.setenv("SHOGIBOARDQ_MCP_HTTP_PORT", "not-an-int")
    assert entry.main([]) == 2
    assert "SHOGIBOARDQ_MCP_HTTP_PORT" in capsys.readouterr().err

    monkeypatch.setenv("SHOGIBOARDQ_MCP_HTTP_PORT", "8765")
    monkeypatch.setenv("SHOGIBOARDQ_MCP_HTTP_HOST", "0.0.0.0")
    monkeypatch.setenv("SHOGIBOARDQ_MCP_HTTP_TOKEN", "test-secret-token-for-validation-0123456789")
    assert entry.main([]) == 2
    assert "Error:" in capsys.readouterr().err


def test_main_parses_streamable_http_env_and_runs(monkeypatch):
    from shogiboardq_mcp import http_transport

    monkeypatch.setattr(entry, "_mcp_version", lambda: "2.2.0")
    monkeypatch.setenv("SHOGIBOARDQ_MCP_TRANSPORT", "streamable-http")
    monkeypatch.setenv("SHOGIBOARDQ_MCP_HTTP_HOST", "127.0.0.1")
    monkeypatch.setenv("SHOGIBOARDQ_MCP_HTTP_PORT", "9876")
    monkeypatch.setenv("SHOGIBOARDQ_MCP_HTTP_PATH", "/rpc")
    monkeypatch.setenv("SHOGIBOARDQ_MCP_STATELESS_HTTP", "1")
    monkeypatch.setenv("SHOGIBOARDQ_MCP_JSON_RESPONSE", "1")
    monkeypatch.setenv("SHOGIBOARDQ_MCP_HTTP_TOKEN", "unit-test-token-0123456789abcdef0123456789")
    monkeypatch.delenv("SHOGIBOARDQ_MCP_HTTP_ISSUER_URL", raising=False)

    captured: list[tuple[http_transport.HttpTransportConfig, bool]] = []

    async def _fake_run(config: http_transport.HttpTransportConfig, *, generated_token: bool = False) -> None:
        captured.append((config, generated_token))

    monkeypatch.setattr(http_transport, "run_streamable_http", _fake_run)
    assert entry.main([]) == 0
    assert len(captured) == 1
    cfg, generated = captured[0]
    assert generated is False
    assert cfg.host == "127.0.0.1"
    assert cfg.port == 9876
    assert cfg.path == "/rpc"
    assert cfg.stateless_http is True
    assert cfg.json_response is True
    assert cfg.token == "unit-test-token-0123456789abcdef0123456789"
