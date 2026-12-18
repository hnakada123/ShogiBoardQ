"""Resource and catalog subscriptions for both MCP 2026-07-28 and handshake-era clients.

- 2026-07-28 clients open a stream via ``subscriptions/listen``, served by the SDK's
  ``ListenHandler`` over ``InMemorySubscriptionBus``.
- Handshake-era clients (2024-11-05 .. 2025-11-25) call ``resources/subscribe`` and
  ``resources/unsubscribe`` and receive ``notifications/resources/updated``.
"""

from __future__ import annotations

import logging
from collections import OrderedDict
from typing import Any

import mcp.types as types
from mcp.server.context import ServerRequestContext
from mcp.shared.exceptions import MCPError
from mcp.server.subscriptions import (
    InMemorySubscriptionBus,
    ListenHandler,
    PromptsListChanged,
    ResourcesListChanged,
    ResourceUpdated,
    ToolsListChanged,
)

from .resources import is_known_resource_uri

log = logging.getLogger(__name__)

MAX_SUBSCRIPTION_URI_CHARS = 256
MAX_LEGACY_URIS_PER_CONN = 32
MAX_LEGACY_CONNECTIONS = 64


class SubscriptionManager:
    """Unified fan-out for modern ``subscriptions/listen`` and legacy ``resources/subscribe``."""

    def __init__(
        self,
        *,
        max_subscriptions: int = 128,
        max_buffered_events: int = 256,
        max_legacy_uris_per_conn: int = MAX_LEGACY_URIS_PER_CONN,
        max_legacy_connections: int = MAX_LEGACY_CONNECTIONS,
    ) -> None:
        self.bus = InMemorySubscriptionBus()
        self.listen_handler = ListenHandler(
            self.bus,
            max_subscriptions=max_subscriptions,
            max_buffered_events=max_buffered_events,
        )
        self._max_legacy_uris_per_conn = max_legacy_uris_per_conn
        self._max_legacy_connections = max_legacy_connections
        # Legacy handshake-era subscriptions keyed by connection identity -> (session, subscribed URIs), LRU ordered.
        self._legacy: OrderedDict[int, tuple[Any, set[str]]] = OrderedDict()

    @staticmethod
    def _validate_uri(uri: str) -> None:
        if (
            not uri
            or len(uri) > MAX_SUBSCRIPTION_URI_CHARS
            or any(ord(ch) < 0x20 or ord(ch) == 0x7F or ch.isspace() for ch in uri)
            or not is_known_resource_uri(uri)
        ):
            raise MCPError(types.INVALID_PARAMS, f"Invalid or unknown resource URI for subscription: {uri[:64]!r}")

    @staticmethod
    def _connection_key(ctx: ServerRequestContext[Any, Any]) -> int:
        conn = getattr(ctx.session, "_connection", None)
        return id(conn) if conn is not None else id(ctx.session)

    async def subscribe_legacy(
        self,
        ctx: ServerRequestContext[Any, Any],
        params: types.SubscribeRequestParams,
    ) -> types.EmptyResult:
        uri = str(params.uri)
        self._validate_uri(uri)
        key = self._connection_key(ctx)
        entry = self._legacy.get(key)
        if entry is None:
            while len(self._legacy) >= self._max_legacy_connections:
                self._legacy.popitem(last=False)
            self._legacy[key] = (ctx.session, {uri})
        else:
            uris = entry[1]
            if uri not in uris and len(uris) >= self._max_legacy_uris_per_conn:
                raise MCPError(
                    types.INVALID_PARAMS,
                    f"Too many subscribed resource URIs for connection (limit {self._max_legacy_uris_per_conn})",
                )
            uris.add(uri)
            self._legacy[key] = (ctx.session, uris)
            self._legacy.move_to_end(key)
        return types.EmptyResult()

    async def unsubscribe_legacy(
        self,
        ctx: ServerRequestContext[Any, Any],
        params: types.UnsubscribeRequestParams,
    ) -> types.EmptyResult:
        uri = str(params.uri)
        key = self._connection_key(ctx)
        entry = self._legacy.get(key)
        if entry is not None:
            uris = entry[1]
            uris.discard(uri)
            if not uris:
                self._legacy.pop(key, None)
        return types.EmptyResult()

    async def notify_resource_updated(self, uri: str) -> None:
        """Broadcast a resource update to modern listen streams and legacy subscribers."""
        await self.bus.publish(ResourceUpdated(uri=uri))
        stale_keys: list[int] = []
        for key, (session, uris) in list(self._legacy.items()):
            if uri not in uris:
                continue
            try:
                await session.send_resource_updated(uri)
            except Exception:
                log.debug("dropping stale legacy resource subscriber %s", key)
                stale_keys.append(key)
        for key in stale_keys:
            self._legacy.pop(key, None)

    async def notify_tools_list_changed(self) -> None:
        await self.bus.publish(ToolsListChanged())

    async def notify_resources_list_changed(self) -> None:
        await self.bus.publish(ResourcesListChanged())

    async def notify_prompts_list_changed(self) -> None:
        await self.bus.publish(PromptsListChanged())

    def close(self) -> None:
        """Gracefully close all open 2026-07-28 listen streams and drop legacy subscriptions."""
        self.listen_handler.close()
        self._legacy.clear()
