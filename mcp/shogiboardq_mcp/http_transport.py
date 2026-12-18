"""Localhost-only Streamable HTTP transport with mandatory Bearer token authentication.

Design and security invariants (docs/dev/mcp-server.md §11):
- Only loopback bind addresses (``127.0.0.1``, ``localhost``, ``::1``) are accepted.
- A high-entropy Bearer token (>= 32 characters) is required; unauthenticated HTTP
  servers cannot be started. Tokens are validated in constant time.
- DNS rebinding protection (allowed Host/Origin restricted to loopback) is enabled
  automatically by the MCP SDK.
- RFC 9728 Protected Resource Metadata (``/.well-known/oauth-protected-resource/...``)
  and RFC 8707 resource indicator validation (``validate_token_resource=True``) are enabled.
"""

from __future__ import annotations

import contextlib
import hmac
import logging
import os
import secrets
import sys
from collections.abc import AsyncIterator
from dataclasses import dataclass
from pathlib import Path

from mcp.server.auth.provider import AccessToken, TokenVerifier
from mcp.server.auth.settings import AuthSettings
from starlette.applications import Starlette

from . import environment as env_mod
from .server import ServerBundle, build_server_bundle

log = logging.getLogger(__name__)

ALLOWED_LOOPBACK_HOSTS: frozenset[str] = frozenset({"127.0.0.1", "localhost", "::1"})
DEFAULT_HTTP_HOST = "127.0.0.1"
DEFAULT_HTTP_PORT = 8765
DEFAULT_HTTP_PATH = "/mcp"
MIN_TOKEN_LENGTH = 32
REQUIRED_SCOPE = "mcp"


@dataclass(frozen=True)
class HttpTransportConfig:
    host: str = DEFAULT_HTTP_HOST
    port: int = DEFAULT_HTTP_PORT
    path: str = DEFAULT_HTTP_PATH
    token: str = ""
    stateless_http: bool = False
    json_response: bool = False
    issuer_url: str | None = None

    def validate(self) -> None:
        if self.host not in ALLOWED_LOOPBACK_HOSTS:
            raise ValueError(
                f"Streamable HTTP is restricted to loopback hosts ({', '.join(sorted(ALLOWED_LOOPBACK_HOSTS))}); "
                f"refusing to bind to {self.host!r}"
            )
        if not (0 <= self.port <= 65535):
            raise ValueError(f"Invalid HTTP port {self.port!r}; expected 0..65535")
        if not self.path.startswith("/") or " " in self.path:
            raise ValueError(f"HTTP path must start with '/' and contain no spaces, got {self.path!r}")
        if len(self.token) < MIN_TOKEN_LENGTH:
            raise ValueError(
                f"Streamable HTTP requires a Bearer token of at least {MIN_TOKEN_LENGTH} characters "
                "(set SHOGIBOARDQ_MCP_HTTP_TOKEN, SHOGIBOARDQ_MCP_HTTP_TOKEN_FILE, or pass --generate-token)"
            )

    @property
    def base_url(self) -> str:
        formatted_host = f"[{self.host}]" if ":" in self.host else self.host
        return f"http://{formatted_host}:{self.port}"

    @property
    def resource_server_url(self) -> str:
        return f"{self.base_url}{self.path}"


def resolve_http_token(*, generate: bool = False) -> tuple[str, bool]:
    """Read the Bearer token from environment/file, or generate an ephemeral one when requested.

    Returns ``(token, generated)``. Tokens are never accepted as CLI arguments so they do not
    appear in process listings.
    """
    env_token = os.environ.get("SHOGIBOARDQ_MCP_HTTP_TOKEN", "").strip()
    if env_token:
        return env_token, False

    token_file = os.environ.get("SHOGIBOARDQ_MCP_HTTP_TOKEN_FILE", "").strip()
    if token_file:
        path = Path(token_file)
        if not path.is_file():
            raise ValueError(f"SHOGIBOARDQ_MCP_HTTP_TOKEN_FILE does not exist or is not a file: {token_file}")
        file_token = path.read_text(encoding="utf-8").strip()
        return file_token, False

    if generate or os.environ.get("SHOGIBOARDQ_MCP_HTTP_GENERATE_TOKEN") == "1":
        return secrets.token_urlsafe(32), True

    raise ValueError(
        "Streamable HTTP requires a Bearer token. Set SHOGIBOARDQ_MCP_HTTP_TOKEN (>= 32 chars), "
        "SHOGIBOARDQ_MCP_HTTP_TOKEN_FILE, or pass --generate-token."
    )


class StaticBearerTokenVerifier(TokenVerifier):
    """Constant-time Bearer token verifier bound to this local resource server URL."""

    def __init__(self, expected_token: str, *, resource_server_url: str, scopes: list[str] | None = None) -> None:
        if len(expected_token) < MIN_TOKEN_LENGTH:
            raise ValueError(f"Bearer token must be at least {MIN_TOKEN_LENGTH} characters")
        self._expected_bytes = expected_token.encode("utf-8")
        self._resource_url = resource_server_url
        self._scopes = list(scopes) if scopes is not None else [REQUIRED_SCOPE]

    async def verify_token(self, token: str) -> AccessToken | None:
        if not token:
            return None
        if not hmac.compare_digest(token.encode("utf-8"), self._expected_bytes):
            return None
        return AccessToken(
            token=token,
            client_id="shogiboardq-local-client",
            scopes=list(self._scopes),
            resource=self._resource_url,
            subject="local-operator",
        )


def build_streamable_http_app(
    config: HttpTransportConfig,
    *,
    bundle: ServerBundle | None = None,
) -> tuple[Starlette, ServerBundle]:
    """Construct a localhost-only, Bearer-authenticated Streamable HTTP Starlette application."""
    config.validate()
    owned_bundle = bundle if bundle is not None else build_server_bundle()

    auth_settings = AuthSettings(
        issuer_url=config.issuer_url or config.base_url,  # type: ignore[arg-type]
        resource_server_url=config.resource_server_url,  # type: ignore[arg-type]
        required_scopes=[REQUIRED_SCOPE],
        validate_token_resource=True,
    )
    verifier = StaticBearerTokenVerifier(
        config.token,
        resource_server_url=str(auth_settings.resource_server_url),
        scopes=[REQUIRED_SCOPE],
    )

    app = owned_bundle.server.streamable_http_app(
        streamable_http_path=config.path,
        json_response=config.json_response,
        stateless_http=config.stateless_http,
        host=config.host,
        auth=auth_settings,
        token_verifier=verifier,
    )

    # Wrap the SDK's session_manager lifespan so ShogiBoardQ jobs/app/subscriptions clean up on exit.
    sdk_lifespan = app.router.lifespan_context

    @contextlib.asynccontextmanager
    async def _combined_lifespan(starlette_app: Starlette) -> AsyncIterator[None]:
        await env_mod.ensure_loaded()
        try:
            async with sdk_lifespan(starlette_app):
                yield
        finally:
            await owned_bundle.shutdown()

    app.router.lifespan_context = _combined_lifespan
    return app, owned_bundle


async def run_streamable_http(config: HttpTransportConfig, *, generated_token: bool = False) -> None:
    """Serve the MCP server over localhost Streamable HTTP using uvicorn."""
    import uvicorn

    app, _ = build_streamable_http_app(config)
    print(f"ShogiBoardQ MCP Streamable HTTP listening on {config.resource_server_url}", file=sys.stderr)
    if generated_token:
        print(f"Generated ephemeral Bearer token: {config.token}", file=sys.stderr)

    uv_config = uvicorn.Config(
        app,
        host=config.host,
        port=config.port,
        log_level="debug" if os.environ.get("SHOGIBOARDQ_MCP_DEBUG") else "warning",
    )
    server = uvicorn.Server(uv_config)
    await server.serve()
