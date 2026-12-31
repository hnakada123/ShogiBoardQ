"""Phase 2 tool handlers: operations on a running ``ShogiBoardQ --automation``."""

from __future__ import annotations

import json
import ntpath
from collections.abc import Awaitable, Callable
from typing import Any

from . import formatting as fmt
from . import paths
from . import specs
from .app_client import AppClient
from .environment import unrestricted_ui_allowed
from .tooldefs import TOOL_SPECS, ToolSpec

Result = tuple[str, dict[str, Any]]
Handler = Callable[[dict[str, Any]], Awaitable[Result]]


class AppTools:
    def __init__(self, client: AppClient) -> None:
        self.client = client

    def proxy_handlers(self) -> dict[str, Handler]:
        """Build handlers for pass-through automation tools directly from TOOL_SPECS metadata."""
        handlers: dict[str, Handler] = {}
        for name, spec in TOOL_SPECS.items():
            if spec.op_kind == "method" and spec.op_name and spec.proxy_template is not None:
                handlers[name] = self._make_proxy(spec)
        return handlers

    def _make_proxy(self, spec: ToolSpec) -> Handler:
        method = spec.op_name
        assert method is not None
        template = spec.proxy_template
        assert template is not None
        call = self.client.call_queued if spec.queued else self.client.call

        async def _handler(args: dict[str, Any]) -> Result:
            result = await call(method, specs.passed_on("method", method, args))
            text = json.dumps(result, ensure_ascii=False) if template == "json" else template.format_map(result)
            return text, result

        return _handler

    async def get_app_state(self, args: dict[str, Any]) -> Result:
        state = await self.client.call("app.state")
        if not unrestricted_ui_allowed():
            # Defense in depth when connected to a manually started unrestricted app (H-1).
            state = dict(state)
            raw_file = state.get("kifu_file")
            if isinstance(raw_file, str) and raw_file:
                state["kifu_file"] = ntpath.basename(raw_file)
            state["dialogs"] = []
        dialogs = state.get("dialogs") or []
        dialog_labels = ", ".join(fmt.untrusted(str(d.get("title") or d.get("object_name", "?"))) for d in dialogs)
        text = (
            f"ShogiBoardQ is {state.get('ui_state', '?')} (play mode {state.get('play_mode', '?')}), "
            f"ply {state.get('current_ply', 0)}/{state.get('total_plies', 0)}"
            + (f", file {fmt.untrusted(str(state['kifu_file']))}" if state.get("kifu_file") else ", no file")
            + (", unsaved changes" if state.get("dirty") else "")
            + (f". Open dialogs: {dialog_labels}" if dialogs else ".")
        )
        return text, state

    async def get_coaching_context(self, args: dict[str, Any]) -> Result:
        ctx = await self.client.call("coach.context")
        state = ctx.get("state", "unavailable")
        if state == "unavailable":
            return "Coaching is not available in the current game/application state.", ctx
        if state == "closed":
            sfen = ctx.get("main_sfen")
            extra = f" Main board SFEN: {sfen}" if sfen else ""
            return f"Coaching dialog is closed.{extra}", ctx
        if state in ("waiting", "analyzing", "ready"):
            return f"Coaching dialog is {state} (SFEN: {ctx.get('sfen', '')}).", ctx
        if state == "hint":
            level = ctx.get("hint_level", 0)
            lines = [f"Coaching dialog is at hint level {level}/3 (SFEN: {ctx.get('sfen', '')})."]
            if ctx.get("hint"):
                lines.append(f"Hint: {ctx['hint']}")
            if ctx.get("piece_hint"):
                lines.append(f"Piece hint: {ctx['piece_hint']}")
            if ctx.get("move"):
                lines.append(f"Move: {ctx['move']}")
            return "\n".join(lines), ctx
        cand = ctx.get("candidate") or {}
        alt = ctx.get("alternative") or {}
        lines = [
            f"Coaching dialog ({ctx.get('mode', 'practice')}, selected={ctx.get('selected', 'candidate')}) "
            f"SFEN: {ctx.get('sfen', '')}",
            f"Candidate: {cand.get('move', '?')} — {cand.get('title', '')}",
        ]
        if alt:
            lines.append(f"Alternative: {alt.get('move', '?')} — {alt.get('title', '')}")
        if ctx.get("defense_comparison"):
            lines.append(f"Defense comparison: {ctx['defense_comparison']}")
        if ctx.get("score_note"):
            lines.append(f"Score note: {ctx['score_note']}")
        return "\n".join(lines), ctx

    async def get_position(self, args: dict[str, Any]) -> Result:
        pos = await self.client.call("position.get")
        moves = pos.get("moves") or []
        text = f"SFEN: {pos.get('sfen')}\nply {pos.get('ply', 0)}"
        if moves:
            text += f", moves from start: {fmt.pv_text(moves, 60)}"
        return text, pos

    async def get_clipboard(self, args: dict[str, Any]) -> Result:
        result = await self.client.call("clipboard.get", args)
        if result["text"]:
            return fmt.untrusted(result["text"]), result
        return f"Clipboard image: {result['image_width']} x {result['image_height']}", result

    async def set_position(self, args: dict[str, Any]) -> Result:
        result = await self.client.call("position.set", {"sfen": args["sfen"], "discard_unsaved": bool(args.get("discard_unsaved"))})
        return f"Position set: {result.get('sfen')}", result

    async def load_kifu(self, args: dict[str, Any]) -> Result:
        params: dict[str, Any] = {"discard_unsaved": bool(args.get("discard_unsaved"))}
        if args.get("path"):
            params["path"] = str(paths.resolve_read_path(args["path"], "path"))
        else:
            params["text"] = args["text"]
        result = await self.client.call("kifu.load", params, timeout=60)
        if result.get("warnings"):
            result["warnings"] = [str(w) for w in result["warnings"][:200]]
            result, _ = fmt.cap_free_text(result, 4000)
        text = f"Loaded {result.get('total_plies', 0)} plies"
        if result.get("kifu_file"):
            text += f" from {fmt.untrusted(str(result['kifu_file']))}"
        text += "."
        # A record cut short at an unreadable move must not read as fully loaded (the structured result has them too).
        if result.get("warnings"):
            text += "\nWarnings: " + fmt.untrusted("; ".join(str(w) for w in result["warnings"]))
        return text, result

    async def save_kifu(self, args: dict[str, Any]) -> Result:
        # The extensions of the application's Save As (kifu.save refuses the position-only .sfen)
        path = paths.resolve_write_path(args["path"], bool(args.get("overwrite")), "path", paths.KIFU_SAVE)
        params: dict[str, Any] = {"path": str(path), "overwrite": bool(args.get("overwrite"))}
        if not unrestricted_ui_allowed():
            # Keep the user's Save target and dirty state intact even if connected to an unrestricted app (H-1).
            params["export_only"] = True
        result = await self.client.call("kifu.save", params)
        text = f"Saved {result.get('format', '')} record to {result.get('path')}"
        if result.get("lost"):
            text += f"\nNot written in this format: {', '.join(result['lost'])}."
        return text, result

    async def get_kifu(self, args: dict[str, Any]) -> Result:
        params = {
            "format": args["format"],
            "from_ply": int(args["from_ply"]),
            "max_moves": int(args["max_moves"]),
        }
        if params["format"] == "moves":
            params["line"] = args["line"]
        result = await self.client.call("kifu.get", params)
        if params["format"] == "moves":
            # max_chars also bounds what the record's author wrote (comments, bookmarks)
            result, free_text_cut = fmt.cap_free_text(result, int(args["max_chars"]))
            result["free_text_truncated"] = free_text_cut
            moves = result.get("moves") or []
            line_index = result.get("line", 0)
            line_label = "main line" if line_index == 0 else f"variation line {line_index}"
            lines = [f"{result.get('total_plies', 0)} plies total ({line_label}); "
                     f"showing {len(moves)} from ply {params['from_ply']}."]
            if free_text_cut:
                lines.append("Comments or bookmarks were cut to max_chars (free_text_truncated).")
            if result.get("opening_bookmark"):
                lines.append(f"Start position bookmark: {fmt.untrusted(result['opening_bookmark'])}")
            if result.get("opening_comment"):
                lines.append(f"Start position comment: {fmt.untrusted(result['opening_comment'])}")
            for m in moves:
                extra = ""
                if m.get("time"):
                    extra += f"  {fmt.untrusted(str(m['time']))}"
                if m.get("comment"):
                    extra += f"  # {fmt.untrusted(m['comment'])}"
                move_text = fmt.untrusted(str(m.get("text", ""))) if m.get("text") else ""
                lines.append(f"{m.get('ply'):>4} {move_text} ({m.get('usi', '')}){extra}")
            return "\n".join(lines), result
        text, truncated = fmt.truncate_text(result.get("text", ""), int(args["max_chars"]))
        result["text"] = text
        result["truncated"] = truncated
        return fmt.untrusted(text), result

    async def goto_ply(self, args: dict[str, Any]) -> Result:
        result = await self.client.call("kifu.goto", {"ply": int(args["ply"])})
        return f"Now at ply {result.get('ply')}: {result.get('sfen', '')}", result

    async def list_actions(self, args: dict[str, Any]) -> Result:
        result = await self.client.call("action.list")
        actions = result.get("actions", [])
        lines = [
            f"  {a['name']:<32} {a.get('text', '')}"
            + ("" if a.get("enabled", True) else " [disabled]")
            + (" [checked]" if a.get("checked") else "")
            for a in actions
        ]
        return "Allowed actions:\n" + "\n".join(lines), result

    async def list_docks(self, args: dict[str, Any]) -> Result:
        result = await self.client.call("dock.list")
        lines = [f"{d['object_name']}: {d['title']}, area={d['area']}, "
                 f"floating={d['floating']}, hidden={d['hidden']}, exposed={d['exposed']}"
                 for d in result["docks"]]
        return "\n".join(lines), result

    async def capture_screenshot(self, args: dict[str, Any]) -> Result:
        output_dir = paths.resolve_output_dir(args.get("output_dir"))
        result = await self.client.call("screenshot.capture", {"target": args["target"], "output_dir": str(output_dir)})
        return f"Screenshot saved to {result.get('path')} ({result.get('width')}x{result.get('height')} px).", result

    async def list_dialogs(self, args: dict[str, Any]) -> Result:
        result = await self.client.call("dialog.list")
        windows = result.get("windows", [])
        lines = [
            f"  {w.get('class', '?')} {w.get('object_name') or '(unnamed)'} [{w.get('selector', '')}] — \"{fmt.untrusted(str(w.get('title', '')))}\""
            + (" [modal]" if w.get("modal") else "") + (" [active]" if w.get("active") else "")
            for w in windows
        ]
        return ("Open windows:\n" + "\n".join(lines)) if lines else "No windows are open.", result

    async def close_dialog(self, args: dict[str, Any]) -> Result:
        result = await self.client.call_queued("dialog.close", {"target": args["target"]})
        return f"Closed {result.get('object_name') or result.get('title') or args['target']}.", result

    async def get_widget_text(self, args: dict[str, Any]) -> Result:
        result = await self.client.call("widget.text", args)
        lines = []
        for w in result.get("widgets", []):
            name = f"{w.get('object_name') or '(unnamed)'} [{w.get('selector', '')}]"
            if "board_sfen" in w:
                lines.append(f"{w.get('class')} {name}: {w['board_sfen']}, flipped={w.get('flipped')}, geometry={w.get('geometry')}")
            elif "rows" in w:
                lines.append(f"{w.get('class')} {name}: {len(w['rows'])} rows")
                for row in w["rows"]:
                    lines.append("    " + " | ".join(str(c) for c in row))
            elif "items" in w:
                lines.append(f"{w.get('class')} {name}: " + ", ".join(str(i) for i in w["items"]))
            elif "nodes" in w:
                lines.append(f"{w.get('class')} {name}: " + json.dumps(w["nodes"], ensure_ascii=False))
            else:
                lines.append(f"{w.get('class')} {name}: {w.get('text', w.get('value', w.get('color', '')))}")
        if not lines:
            return "No readable widgets found.", result
        shown, truncated = fmt.truncate_text("\n".join(lines), 30000)
        suffix = "\n(truncated)" if truncated else ""
        return fmt.untrusted(shown) + suffix, result
