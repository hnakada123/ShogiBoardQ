"""Tests for localhost-only Streamable HTTP transport with mandatory Bearer authentication."""

from __future__ import annotations

import secrets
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
    monkeypatch.setenv("SHOGIBOARDQ_MCP_HTTP_TOKEN_FILE", str(tok_file))
    resolved, generated = resolve_http_token()
    assert resolved == "b" * 48 and generated is False

    monkeypatch.delenv("SHOGIBOARDQ_MCP_HTTP_TOKEN_FILE")
    resolved, generated = resolve_http_token(generate=True)
    assert len(resolved) >= 32 and generated is True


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
