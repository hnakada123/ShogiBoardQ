"""Tests for localhost-only Streamable HTTP transport with mandatory Bearer authentication."""

from __future__ import annotations

import secrets
import sys
from pathlib import Path

import httpx2
import mcp.types as types
import pytest
from mcp import Client
from mcp.client.streamable_http import streamable_http_client
from mcp_types.version import LATEST_MODERN_VERSION

from shogiboardq_mcp import __main__ as entry
from shogiboardq_mcp.http_transport import (
    HttpTransportConfig,
    StaticBearerTokenVerifier,
    build_streamable_http_app,
    resolve_http_token,
)

pytestmark = pytest.mark.anyio


# ----------------------------------------------------------------------
# 1. Config & security validation
# ----------------------------------------------------------------------
@pytest.mark.parametrize("bad_host", ["0.0.0.0", "::", "192.168.1.10", "example.com", ""])
def test_refuses_non_loopback_hosts(bad_host: str):
    cfg = HttpTransportConfig(host=bad_host, port=8765, token="x" * 40)
    with pytest.raises(ValueError, match="loopback"):
        cfg.validate()


def test_refuses_missing_or_short_token(monkeypatch):
    monkeypatch.delenv("SHOGIBOARDQ_MCP_HTTP_TOKEN", raising=False)
    monkeypatch.delenv("SHOGIBOARDQ_MCP_HTTP_TOKEN_FILE", raising=False)
    monkeypatch.delenv("SHOGIBOARDQ_MCP_HTTP_GENERATE_TOKEN", raising=False)

    with pytest.raises(ValueError, match="Bearer token"):
        resolve_http_token(generate=False)

    with pytest.raises(ValueError, match="at least 32"):
        HttpTransportConfig(host="127.0.0.1", port=8765, token="short").validate()


def test_resolve_token_from_env_file_and_generate(monkeypatch, tmp_path: Path):
    tok = "a" * 48
    monkeypatch.setenv("SHOGIBOARDQ_MCP_HTTP_TOKEN", tok)
    resolved, generated = resolve_http_token()
    assert resolved == tok and generated is False

    monkeypatch.delenv("SHOGIBOARDQ_MCP_HTTP_TOKEN")
    tok_file = tmp_path / "mcp.token"
    tok_file.write_text(f"{'b' * 48}\n", encoding="utf-8")
    tok_file.chmod(0o600)
    monkeypatch.setenv("SHOGIBOARDQ_MCP_HTTP_TOKEN_FILE", str(tok_file))
    resolved, generated = resolve_http_token()
    assert resolved == "b" * 48 and generated is False

    monkeypatch.delenv("SHOGIBOARDQ_MCP_HTTP_TOKEN_FILE")
    resolved, generated = resolve_http_token(generate=True)
    assert len(resolved) >= 32 and generated is True


@pytest.mark.skipif(sys.platform.startswith("win"), reason="Windows has no group/other permission bits")
def test_refuses_group_or_world_readable_token_file(monkeypatch, tmp_path: Path):
    """M1"""
    monkeypatch.delenv("SHOGIBOARDQ_MCP_HTTP_TOKEN", raising=False)
    tok_file = tmp_path / "mcp.token"
    tok_file.write_text(f"{'b' * 48}\n", encoding="utf-8")
    tok_file.chmod(0o644)
    monkeypatch.setenv("SHOGIBOARDQ_MCP_HTTP_TOKEN_FILE", str(tok_file))
    with pytest.raises(ValueError, match="chmod 600"):
        resolve_http_token()


def test_refuses_symlink_token_file(monkeypatch, tmp_path: Path):
    """M1"""
    monkeypatch.delenv("SHOGIBOARDQ_MCP_HTTP_TOKEN", raising=False)
    tok_file = tmp_path / "mcp.token"
    tok_file.write_text(f"{'b' * 48}\n", encoding="utf-8")
    tok_file.chmod(0o600)
    tok_link = tmp_path / "mcp.token.link"
    try:
        tok_link.symlink_to(tok_file)
    except OSError:
        pytest.skip("Symlinks are unavailable")
    monkeypatch.setenv("SHOGIBOARDQ_MCP_HTTP_TOKEN_FILE", str(tok_link))
    with pytest.raises(ValueError, match="symlink|not a regular file"):
        resolve_http_token()


@pytest.mark.parametrize("bad_port", [0, -1, 65536])
def test_refuses_invalid_or_zero_port(bad_port: int):
    cfg = HttpTransportConfig(host="127.0.0.1", port=bad_port, token="x" * 40)
    with pytest.raises(ValueError, match="port"):
        cfg.validate()


@pytest.mark.parametrize("bad_path", ["mcp", "/a b", "/mcp?x=1", "/mcp#frag", "/mcp\r\n", "/../secret", '/mcp"x'])
def test_refuses_unsafe_http_path(bad_path: str):
    cfg = HttpTransportConfig(host="127.0.0.1", port=8765, path=bad_path, token="x" * 40)
    with pytest.raises(ValueError, match="HTTP path"):
        cfg.validate()


@pytest.mark.parametrize("bad_issuer", ["ftp://127.0.0.1:8765", "http://user:pass@127.0.0.1:8765", "http://127.0.0.1:8765?q=1"])
def test_refuses_unsafe_issuer_url(bad_issuer: str):
    cfg = HttpTransportConfig(host="127.0.0.1", port=8765, token="x" * 40, issuer_url=bad_issuer)
    with pytest.raises(ValueError, match="issuer_url"):
        cfg.validate()


def test_uvicorn_config_hardening():
    from shogiboardq_mcp.http_transport import MAX_HTTP_CONCURRENCY, _build_uvicorn_config

    cfg = HttpTransportConfig(host="127.0.0.1", port=8765, token="x" * 40)
    app, _ = build_streamable_http_app(cfg)
    uv_cfg = _build_uvicorn_config(app, cfg)
    assert uv_cfg.proxy_headers is False
    assert uv_cfg.server_header is False
    assert uv_cfg.limit_concurrency == MAX_HTTP_CONCURRENCY


def test_cli_entry_rejects_non_loopback_streamable_http(monkeypatch, capsys):
    monkeypatch.setenv("SHOGIBOARDQ_MCP_HTTP_TOKEN", "t" * 48)
    rc = entry.main(["--transport", "streamable-http", "--host", "0.0.0.0", "--port", "8765"])
    assert rc == 2
    assert "loopback" in capsys.readouterr().err


async def test_static_bearer_verifier_constant_time():
    token = secrets.token_urlsafe(32)
    verifier = StaticBearerTokenVerifier(token, resource_server_url="http://127.0.0.1:8765/mcp")
    assert await verifier.verify_token("") is None
    assert await verifier.verify_token("wrong-" + token) is None
    ok = await verifier.verify_token(token)
    assert ok is not None
    assert ok.scopes == ["mcp"]
    assert ok.resource == "http://127.0.0.1:8765/mcp"


# ----------------------------------------------------------------------
# 2. End-to-end Streamable HTTP over ASGI (auth, PRM, DNS rebinding, MCP 2026-07-28)
# ----------------------------------------------------------------------
async def test_streamable_http_auth_prm_and_dns_rebinding(monkeypatch, server_env):
    for key, value in server_env.items():
        monkeypatch.setenv(key, value)
    token = secrets.token_urlsafe(32)
    cfg = HttpTransportConfig(host="127.0.0.1", port=8765, path="/mcp", token=token, json_response=True)
    app, _ = build_streamable_http_app(cfg)

    async with app.router.lifespan_context(app):
        transport = httpx2.ASGITransport(app=app)
        async with httpx2.AsyncClient(transport=transport, base_url="http://127.0.0.1:8765") as http:
            # 1) RFC 9728 Protected Resource Metadata endpoint is accessible without token.
            prm = await http.get("/.well-known/oauth-protected-resource/mcp")
            assert prm.status_code == 200
            prm_body = prm.json()
            assert prm_body["resource"] == "http://127.0.0.1:8765/mcp"
            assert prm_body["authorization_servers"] == ["http://127.0.0.1:8765"]
            assert "mcp" in prm_body["scopes_supported"]
            assert "header" in prm_body["bearer_methods_supported"]

            # 2) Unauthenticated request to /mcp is refused with 401 + WWW-Authenticate.
            unauth = await http.post("/mcp", json={"jsonrpc": "2.0", "id": 1, "method": "server/discover"})
            assert unauth.status_code == 401
            www_auth = unauth.headers.get("www-authenticate", "")
            assert "Bearer" in www_auth
            assert 'resource_metadata="http://127.0.0.1:8765/.well-known/oauth-protected-resource/mcp"' in www_auth

            # 3) Wrong Bearer token is refused with 401.
            bad_auth = await http.post(
                "/mcp",
                headers={"Authorization": "Bearer wrong-token-value"},
                json={"jsonrpc": "2.0", "id": 1, "method": "server/discover"},
            )
            assert bad_auth.status_code == 401

            # 4) DNS rebinding protection rejects forged Host header even with a valid Bearer token.
            rebind = await http.post(
                "/mcp",
                headers={
                    "Authorization": f"Bearer {token}",
                    "Host": "evil.example:8765",
                    "Accept": "application/json, text/event-stream",
                    "MCP-Protocol-Version": LATEST_MODERN_VERSION,
                },
                json={"jsonrpc": "2.0", "id": 1, "method": "server/discover"},
            )
            assert rebind.status_code == 421

            # 5) Port-pinned Origin allowlist rejects wildcard-bypass and cross-port origins (M1).
            for bad_origin in ("http://localhost:evil.com", "http://localhost:9999", "http://127.0.0.1:9999"):
                origin_res = await http.post(
                    "/mcp",
                    headers={
                        "Authorization": f"Bearer {token}",
                        "Origin": bad_origin,
                        "Accept": "application/json, text/event-stream",
                        "MCP-Protocol-Version": LATEST_MODERN_VERSION,
                    },
                    json={"jsonrpc": "2.0", "id": 1, "method": "server/discover"},
                )
                assert origin_res.status_code == 403, bad_origin


async def test_streamable_http_mcp_client_end_to_end(monkeypatch, server_env):
    for key, value in server_env.items():
        monkeypatch.setenv(key, value)
    token = secrets.token_urlsafe(32)
    cfg = HttpTransportConfig(host="127.0.0.1", port=8765, path="/mcp", token=token, stateless_http=True)
    app, _ = build_streamable_http_app(cfg)

    async with app.router.lifespan_context(app):
        transport = httpx2.ASGITransport(app=app)
        async with httpx2.AsyncClient(
            transport=transport,
            headers={"Authorization": f"Bearer {token}"},
        ) as authed_http:
            async with Client(
                streamable_http_client("http://127.0.0.1:8765/mcp", http_client=authed_http),
                mode="auto",
            ) as client:
                assert client.protocol_version == LATEST_MODERN_VERSION
                assert client.server_info is not None and client.server_info.title == "ShogiBoardQ"

                tools = await client.list_tools()
                assert len(tools.tools) == 45

                res = await client.call_tool("validate_sfen", {"sfen": "startpos"})
                assert not res.is_error
                assert res.structured_content["legal_move_count"] == 30

                prompts = await client.list_prompts()
                assert len(prompts.prompts) == 4

                templates = await client.list_resource_templates()
                assert len(templates.resource_templates) == 4

                comp = await client.complete(
                    types.ResourceTemplateReference(type="ref/resource", uri="shogiboardq://tools/{name}/schema"),
                    {"name": "name", "value": "validate_"},
                )
                assert comp.completion.values == ["validate_sfen"]
