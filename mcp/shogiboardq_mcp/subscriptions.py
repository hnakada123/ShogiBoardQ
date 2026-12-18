"""Resource and catalog subscriptions for both MCP 2026-07-28 and handshake-era clients.

- 2026-07-28 clients open a stream via ``subscriptions/listen``, served by the SDK's
  ``ListenHandler`` over ``InMemorySubscriptionBus``.
- Handshake-era clients (2024-11-05 .. 2025-11-25) call ``resources/subscribe`` and
  ``resources/unsubscribe`` and receive ``notifications/resources/updated``.
"""

from __future__ import annotations

import logging
from typing import Any

import mcp.types as types
from mcp.server.context import ServerRequestContext
from mcp.server.subscriptions import (
    InMemorySubscriptionBus,
    ListenHandler,
    PromptsListChanged,
    ResourcesListChanged,
    ResourceUpdated,
    ToolsListChanged,
)

log = logging.getLogger(__name__)


class SubscriptionManager:
    """Unified fan-out for modern ``subscriptions/listen`` and legacy ``resources/subscribe``."""

    def __init__(self, *, max_subscriptions: int = 128, max_buffered_events: int = 256) -> None:
        self.bus = InMemorySubscriptionBus()
        self.listen_handler = ListenHandler(
            self.bus,
            max_subscriptions=max_subscriptions,
            max_buffered_events=max_buffered_events,
        )
        # Legacy handshake-era subscriptions keyed by connection identity -> (session, subscribed URIs).
        self._legacy: dict[int, tuple[Any, set[str]]] = {}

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
        key = self._connection_key(ctx)
        entry = self._legacy.get(key)
        if entry is None:
            self._legacy[key] = (ctx.session, {uri})
        else:
            self._legacy[key] = (ctx.session, entry[1] | {uri})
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
