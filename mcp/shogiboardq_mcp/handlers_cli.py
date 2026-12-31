"""Phase 1 tool handlers: everything that runs through ``shogiboardq-cli``.

Each handler returns ``(text, structured)`` where ``text`` is a short human
readable summary and ``structured`` matches the tool's outputSchema.
"""

from __future__ import annotations

import json
import os
import tempfile
from collections.abc import Iterator
from contextlib import contextmanager
from pathlib import Path
from typing import Any

from . import formatting as fmt
from . import paths
from . import specs
from .cli_backend import list_registered_engines, run_cli
from .environment import unrestricted_ui_allowed
from .errors import ToolError
from .jobs import Job, JobManager

# Game information and warnings returned at most (a record can have any number of header lines).
MAX_LIST_ITEMS = 200

Result = tuple[str, dict[str, Any]]


class CliTools:
    def __init__(self, jobs: JobManager) -> None:
        self.jobs = jobs

    # ------------------------------------------------------------------ helpers
    @staticmethod
    def command(command: str, args: dict[str, Any], **values: Any) -> list[str]:
        """The CLI call for a tool: the arguments that belong to the command, as --params-json.

        The commands have the same parameter names as the tools (CliCommandSpecs), so they pass unchanged;
        ``values`` replaces some of them (a resolved path), and None removes one.
        """
        params = {key: value for key, value in specs.passed_on("command", command, {**args, **values}).items()
                  if value is not None}
        return [command, "--params-json", json.dumps(params, ensure_ascii=False)]

    @staticmethod
    @contextmanager
    def kifu_input(args: dict[str, Any]) -> Iterator[tuple[str | None, dict[str, Any]]]:
        """Validate the record source (``input_path`` or ``text``) without mutating ``args``.

        Yields ``(resolved_input_path_or_none, effective_args)``. For ``text`` inputs, callers pass parameters
        via ``--params-file`` (``kifu_command``) so the CLI parses text via ``parseText`` rather than a ``.txt`` file.
        """
        effective = dict(args)
        if effective.get("input_path"):
            resolved = paths.resolve_read_path(effective["input_path"], "input_path")
            # Unlike the other record extensions, .json is also used by settings and credentials: read it as JKF only.
            if resolved.suffix.lower() == ".json":
                if effective.get("input_format", "auto") not in ("auto", "jkf"):
                    raise ToolError("invalid_argument", "A .json file can only be read as JKF (input_format auto or jkf).")
                # Without this, a .json that is not JSON would be read as KIF and its lines could come back as moves.
                effective["input_format"] = "jkf"
            yield str(resolved), effective
            return
        input_format = effective.get("input_format", "auto")
        choices = specs.operation("command", "convert-kifu")["properties"]["input_format"]["enum"]
        if input_format not in choices:
            raise ToolError("invalid_argument", f"input_format must be one of {', '.join(choices)}")
        yield None, effective

    @classmethod
    @contextmanager
    def kifu_command(cls, command: str, args: dict[str, Any], **values: Any) -> Iterator[tuple[list[str], dict[str, Any]]]:
        """Build CLI args for kifu commands; pass ``text`` via a temporary ``--params-file`` JSON file."""
        with cls.kifu_input(args) as (input_path, effective_args):
            if input_path is not None:
                yield cls.command(command, effective_args, text=None, input_path=input_path, **values), effective_args
                return
            params = {
                key: value
                for key, value in specs.passed_on("command", command, {**effective_args, "input_path": None, **values}).items()
                if value is not None
            }
            fd, name = tempfile.mkstemp(prefix="shogiboardq-mcp-", suffix=".json")
            try:
                with os.fdopen(fd, "w", encoding="utf-8") as fh:
                    json.dump(params, fh, ensure_ascii=False)
                yield [command, "--params-file", name], effective_args
            finally:
                try:
                    Path(name).unlink()
                except OSError:
                    pass

    # ------------------------------------------------------------------ simple tools
    async def convert_kifu(self, args: dict[str, Any]) -> Result:
        # Check the output path first, so a rejected path leaves no temporary file behind.
        output_path = None
        if args.get("output_path"):
            output_path = paths.resolve_write_path(args["output_path"], bool(args.get("overwrite")))
        with self.kifu_command("convert-kifu", args,
                               output_path=str(output_path) if output_path is not None else None) as (cli_args, _):
            result = await run_cli(cli_args, timeout=120)

        structured = {k: result[k] for k in ("input_format", "output_format", "initial_sfen", "is_hirate", "ply_count",
                                              "line_count", "usi_moves", "sfens", "moves", "opening_comment",
                                              "opening_bookmark", "game_info", "has_branches", "variations_dropped",
                                              "lost", "warnings")
                      if k in result}
        # The lists follow the record, so cap them like the text (max_chars): a long record must not flood the client.
        max_moves = int(args["max_moves"])
        moves_truncated = len(structured.get("usi_moves", [])) > max_moves
        if moves_truncated:
            structured["usi_moves"] = structured["usi_moves"][:max_moves]
            structured["moves"] = structured.get("moves", [])[:max_moves]
            structured["sfens"] = structured.get("sfens", [])[:max_moves + 1]
        structured["moves_truncated"] = moves_truncated
        for key in ("game_info", "warnings"):
            if key in structured:
                structured[key] = structured[key][:MAX_LIST_ITEMS]
        # max_chars also bounds what the record's author wrote (comments, game information, warnings)
        structured, free_text_cut = fmt.cap_free_text(structured, int(args["max_chars"]))
        structured["free_text_truncated"] = free_text_cut
        # Whether the start is the initial position and whether the output lost the variations are decided by the
        # CLI (Handicaps::isHirate, KifuExport::writesVariations), so the rules are not copied here.
        start = "the initial position" if result.get("is_hirate") else result["initial_sfen"]
        output_name = result["output_format"].upper()
        text_lines = [
            f"Converted {result['input_format'].upper()} → {output_name}: {result['ply_count']} moves from {start}."
        ]
        if result.get("variations_dropped"):
            text_lines.append(f"The record has variations; {output_name} cannot hold them, so only the main line "
                              "is exported.")
        lost = [name for name in result.get("lost", []) if name != "variations"]
        if lost:
            text_lines.append(f"Not written in {output_name}: {', '.join(lost)}.")
        if moves_truncated:
            text_lines.append(f"Only the first {max_moves} moves are listed (moves_truncated); ply_count has the full count.")
        if free_text_cut:
            text_lines.append("Comments, game information or warnings were cut to max_chars (free_text_truncated).")
        if structured.get("warnings"):
            text_lines.append("Warnings: " + fmt.untrusted("; ".join(structured["warnings"])))
        if output_path is not None:
            structured["output_path"] = str(output_path)
            structured["truncated"] = False
            text_lines.append(f"Written to {output_path}")
        else:
            text, truncated = fmt.truncate_text(result.get("text", ""), int(args["max_chars"]))
            structured["text"] = text
            structured["truncated"] = truncated
            text_lines.append("")
            text_lines.append(fmt.untrusted(text))
        return "\n".join(text_lines), structured

    async def validate_sfen(self, args: dict[str, Any]) -> Result:
        result = await run_cli(self.command("validate-sfen", args))
        structured = {k: v for k, v in result.items() if k != "ok"}
        if result["valid"]:
            hands = []
            for side in ("black", "white"):
                counts = result.get("hands", {}).get(side, {})
                hands.append(f"{side}: " + (" ".join(f"{p}{n if n > 1 else ''}" for p, n in counts.items()) or "none"))
            text = (
                f"Valid. {'Black' if result['turn'] == 'b' else 'White'} to move"
                f"{' (in check)' if result.get('in_check') else ''}, {result.get('legal_move_count', '?')} legal moves. "
                f"Hands — {'; '.join(hands)}. Normalized: {result['normalized_sfen']}"
            )
        else:
            text = "Invalid SFEN: " + "; ".join(result.get("errors", []))
        return text, structured

    async def list_engines(self, args: dict[str, Any]) -> Result:
        unrestricted = unrestricted_ui_allowed()
        # 制限モードではエンジンの実行ファイルフルパスを開示しない（L12）
        engines = await list_registered_engines(unrestricted=unrestricted, runner=run_cli)
        if not engines:
            text = "No USI engines are registered in ShogiBoardQ. Register engines via Settings > Engine Settings in the GUI."
        else:
            text = "Registered engines:\n" + "\n".join(
                f"  - {e['name']}"
                + ("" if e.get("exists", True) else " (executable missing)")
                + (f" — {e.get('path', '')}" if unrestricted and e.get("path") else "")
                for e in engines
            )
        return text, {"engines": engines}

    async def render_board_image(self, args: dict[str, Any]) -> Result:
        output_path = paths.resolve_image_write_path(args["output_path"], bool(args.get("overwrite")))
        result = await run_cli(self.command("render-board", args, output_path=str(output_path)))
        paths.remember_image_written(output_path)
        structured = {"output_path": result["output_path"], "width": result["width"], "height": result["height"]}
        return f"Board image written to {result['output_path']} ({result['width']}x{result['height']} px).", structured

    async def verify_tsume(self, args: dict[str, Any]) -> Result:
        timeout_s = int(args["timeout_seconds"])
        result = await run_cli(self.command("verify-tsume", args), timeout=timeout_s + 30)
        structured = {k: result[k] for k in ("status", "pv", "queries", "elapsed_ms", "sfen", "target_moves") if k in result}
        explanations = {
            "unique": f"Unique solution in {args['target_moves']} plies: {' '.join(result.get('pv', []))}",
            "multiple": "Not unique: another attacking move also mates on the main line (a cook).",
            "nomate": "No mate: the engine proved the position cannot be mated.",
            "wrong_length": "The shortest mate has a different length than target_moves.",
            "surplus": "Attacker has unused pieces in hand at the end of the main line.",
            "unknown": "Undecided within the time budget; raise timeout_seconds or use a faster engine.",
            "invalid": "The position is not a valid tsume position.",
        }
        text = f"{result['status']}: {explanations.get(result['status'], '')} ({result.get('queries', 0)} engine queries, {result.get('elapsed_ms', 0) / 1000:.1f} s)"
        return text, structured

    # ------------------------------------------------------------------ jobs
    async def analyze_position(self, args: dict[str, Any]) -> Result:
        seconds = int(args["seconds"])
        multipv = int(args["multipv"])
        cli_args = self.command("analyze", args)
        summary = {"engine": args["engine"], "seconds": seconds, "multipv": multipv,
                   "sfen": args.get("sfen") or "startpos", "moves": args.get("moves") or []}
        job = await self.jobs.start("analysis", cli_args, summary, until="started")
        return (
            f"Started analysis job {job.id} with {args['engine']} for {seconds} s (MultiPV {multipv}). "
            f"Call analysis_status or analysis_result with this job_id.",
            {"job_id": job.id, "state": job.state, "engine": args["engine"], "seconds": seconds, "multipv": multipv},
        )

    def _analysis_status(self, job: Job, max_pv: int, final: bool) -> Result:
        status = job.status_base()
        data = job.data
        started = data.get("started", {})
        if started.get("sfen"):
            status["sfen"] = started["sfen"]
        for key in ("depth", "nodes", "nps"):
            if key in data:
                status[key] = data[key]
        if job.result is not None and job.result.get("lines"):
            lines_src = job.result["lines"]
        else:
            lines_src = [data.get("lines", {})[k] for k in sorted(data.get("lines", {}))]
        lines = []
        for line in lines_src:
            entry = {k: v for k, v in line.items() if k not in ("event",)}
            pv = list(entry.get("pv", []))[:max_pv]
            entry["pv"] = pv
            entry["pv_text"] = " ".join(pv)
            lines.append(entry)
        status["lines"] = lines
        if job.result is not None:
            if job.result.get("bestmove"):
                status["bestmove"] = job.result["bestmove"]
            if job.result.get("ponder"):
                status["ponder"] = job.result["ponder"]
        status["partial"] = job.is_active()
        text = [fmt.format_job_header(status)]
        if status.get("bestmove"):
            text.append(f"bestmove {status['bestmove']}" + (f" ponder {status['ponder']}" if status.get("ponder") else ""))
        elif final and job.is_active():
            text.append("still running; lines below are provisional")
        if lines:
            text.extend(fmt.format_lines(lines, max_pv))
        elif job.is_active():
            text.append("  no principal variation received yet")
        if job.error:
            shown_err, _ = fmt.truncate_text(str(job.error), 4000)
            text.append(f"error: {fmt.untrusted(shown_err)}")
        return "\n".join(text), status

    async def analysis_status(self, args: dict[str, Any]) -> Result:
        return self._analysis_status(self.jobs.get(args["job_id"], expected_kind="analysis"), int(args["max_pv_moves"]), final=False)

    async def analysis_result(self, args: dict[str, Any]) -> Result:
        return self._analysis_status(self.jobs.get(args["job_id"], expected_kind="analysis"), int(args["max_pv_moves"]), final=True)

    async def search_mate(self, args: dict[str, Any]) -> Result:
        seconds = int(args["seconds"])
        engine_name = (args.get("engine") or "").strip() or "builtin"
        cli_args = self.command("mate", args)
        summary = {"engine": engine_name, "seconds": seconds, "sfen": args["sfen"], "moves": args.get("moves") or []}
        job = await self.jobs.start("mate", cli_args, summary, until="started")
        return (
            f"Started mate search job {job.id} with {engine_name} for up to {seconds} s. Poll mate_status.",
            {"job_id": job.id, "state": job.state, "engine": engine_name},
        )

    async def mate_status(self, args: dict[str, Any]) -> Result:
        job = self.jobs.get(args["job_id"], expected_kind="mate")
        status = job.status_base()
        started = job.data.get("started", {})
        if started.get("sfen"):
            status["sfen"] = started["sfen"]
        text = [fmt.format_job_header(status)]
        if job.result is not None:
            status["status"] = job.result.get("status")
            status["pv"] = job.result.get("pv", [])
            status["plies"] = job.result.get("plies", len(status["pv"]))
            if status["status"] == "mate":
                text.append(f"mate in {status['plies']} plies: {' '.join(status['pv'])}")
            elif status["status"] == "nomate":
                text.append("no mate (proved by the engine)")
            elif status["status"] == "notimplemented":
                text.append("the engine does not support go mate; choose another engine (e.g. Shidare or KomoringHeights)")
            else:
                text.append("unknown: the engine did not find a mate within the time limit")
        elif job.is_active():
            text.append("searching…")
        if job.error:
            shown_err, _ = fmt.truncate_text(str(job.error), 4000)
            text.append(f"error: {fmt.untrusted(shown_err)}")
        return "\n".join(text), status

    async def generate_tsume(self, args: dict[str, Any]) -> Result:
        # The CLI checks the arguments (an even target_moves is invalid_argument) when the job starts
        target = int(args["target_moves"])
        engine_name = (args.get("engine") or "").strip() or "builtin"
        cli_args = self.command("generate-tsume", args)
        summary = {"engine": engine_name, "target_moves": target,
                   "max_positions": int(args["max_positions"])}
        job = await self.jobs.start("tsume_generation", cli_args, summary, until="started")
        return (
            f"Started tsume generation job {job.id} ({target}-ply problems, up to {summary['max_positions']}) with "
            f"{engine_name}. Poll tsume_generation_status; stop with stop_tsume_generation.",
            {"job_id": job.id, "state": job.state, "engine": engine_name},
        )

    def _tsume_status(self, job: Job, max_positions: int) -> Result:
        status = job.status_base()
        progress = job.result if job.result is not None else job.data.get("progress", {})
        for key in ("generated", "found", "rejected", "inconclusive"):
            status[key] = int(progress.get(key, 0)) if progress else 0
        positions = job.data.get("positions", [])
        dropped = int(job.data.get("positions_dropped", 0))
        status["found"] = max(status["found"], len(positions) + dropped)
        if dropped > 0:
            status["positions_dropped"] = dropped
        status["positions"] = [{"index": p.get("index"), "sfen": p["sfen"], "pv": p.get("pv", [])} for p in positions[:max_positions]]
        if job.result is not None and "stopped" in job.result:
            status["stopped"] = bool(job.result["stopped"])
        text = [fmt.format_job_header(status),
                f"found {status['found']} / generated {status['generated']} candidates "
                f"(rejected by uniqueness check {status['rejected']}, inconclusive {status['inconclusive']})"]
        for p in status["positions"]:
            text.append(f"  {p['index']}. {p['sfen']}  ({' '.join(p['pv'])})")
        if len(positions) > max_positions:
            text.append(f"  … {len(positions) - max_positions} more (raise max_positions)")
        if dropped > 0:
            text.append(f"  warning: {dropped} positions were dropped after exceeding the in-memory cap")
        if job.error:
            shown_err, _ = fmt.truncate_text(str(job.error), 4000)
            text.append(f"error: {fmt.untrusted(shown_err)}")
        return "\n".join(text), status

    async def tsume_generation_status(self, args: dict[str, Any]) -> Result:
        return self._tsume_status(self.jobs.get(args["job_id"], expected_kind="tsume_generation"), int(args["max_positions"]))

    async def stop_tsume_generation(self, args: dict[str, Any]) -> Result:
        job = await self.jobs.stop(args["job_id"], expected_kind="tsume_generation")
        return self._tsume_status(job, 100)

    async def list_jobs(self, args: dict[str, Any]) -> Result:
        jobs = [j.status_base() for j in self.jobs.list()]
        text = "No jobs." if not jobs else "\n".join(fmt.format_job_header(j) for j in jobs)
        return text, {"jobs": jobs}

    async def cancel_job(self, args: dict[str, Any]) -> Result:
        job = await self.jobs.stop(args["job_id"])
        return f"job {job.id} is now {job.state}", {"job_id": job.id, "state": job.state}

    async def analyze_kifu(self, args: dict[str, Any]) -> Result:
        # Text is handed over via a temporary --params-file JSON (a long record does not fit on a command line);
        # the CLI reads it before it reports "started", and the file is removed then.
        with self.kifu_command("analyze-kifu", args) as (cli_args, effective_args):
            summary = {"engine": effective_args["engine"],
                       "seconds_per_position": int(effective_args["seconds_per_position"]),
                       "multipv": int(effective_args["multipv"])}
            job = await self.jobs.start("kifu_analysis", cli_args, summary, until="started")
        started = job.data.get("started", {})
        for key in ("from_ply", "to_ply", "total_positions", "has_branches"):
            if key in started:
                job.summary[key] = started[key]
        if started.get("warnings"):
            capped_warnings = [str(w) for w in started["warnings"][:200]]
            capped, _ = fmt.cap_free_text({"warnings": capped_warnings}, 4000)
            job.summary["warnings"] = capped["warnings"]
        return (f"Started kifu analysis {job.id}: positions {started.get('from_ply')} through {started.get('to_ply')}. "
                "Poll kifu_analysis_status."), job.status_base()

    def _kifu_analysis_status(self, args: dict[str, Any]) -> Result:
        job = self.jobs.get(args["job_id"], expected_kind="kifu_analysis")
        positions = job.data.get("positions", [])
        offset = int(args["offset"])
        limit = int(args["max_positions"])
        max_pv = int(args["max_pv_moves"])
        page = []
        for position in positions[offset:offset + limit]:
            item = {key: value for key, value in position.items() if key != "event"}
            item["lines"] = [{**line, "pv": line.get("pv", [])[:max_pv]} for line in position.get("lines", [])]
            page.append(item)
        dropped = int(job.data.get("positions_dropped", 0))
        result = {**job.status_base(), "completed": len(positions) + dropped, "positions": page,
                  "current_ply": job.data.get("progress", {}).get("current_ply"), "offset": offset,
                  "next_offset": offset + len(page), "truncated": offset + len(page) < len(positions),
                  "partial": job.state != "finished"}
        if dropped > 0:
            result["positions_dropped"] = dropped
        text = [f"{job.id}: {job.state}, {len(positions)}/{job.summary.get('total_positions', '?')} positions; "
                f"returning {len(page)} from offset {offset}."]
        if dropped > 0:
            text.append(f"Warning: {dropped} positions were dropped after exceeding the in-memory cap.")
        if job.error:
            shown_err, _ = fmt.truncate_text(str(job.error), 4000)
            text.append(f"Error: {fmt.untrusted(shown_err)}")
        for position in page:
            text.append(f"Ply {position['ply']}, bestmove {position.get('bestmove', '?')} "
                        "(line scores from the side to move):")
            text.extend(fmt.format_lines(position.get("lines", []), max_pv))
        if result["truncated"]:
            text.append(f"More positions: use offset={result['next_offset']}.")
        return "\n".join(text), result

    async def kifu_analysis_status(self, args: dict[str, Any]) -> Result:
        return self._kifu_analysis_status(args)

    async def kifu_analysis_result(self, args: dict[str, Any]) -> Result:
        return self._kifu_analysis_status(args)

    # ------------------------------------------------------------------ coaching & inspection tools
    @staticmethod
    def _format_score(score: dict[str, Any] | None) -> str:
        if not score:
            return ""
        if "score_mate" in score:
            mate = score["score_mate"]
            if score.get("mate_plies_known", True):
                return f"mate {mate:+d}" if mate != 0 else ("mate +" if score.get("mate_win") else "mate -")
            return "mate +" if score.get("mate_win") else "mate -"
        if "score_cp" in score:
            bound = f" ({score['bound']})" if score.get("bound") else ""
            return f"{score['score_cp']:+d} cp{bound}"
        return ""

    async def get_move_effects(self, args: dict[str, Any]) -> Result:
        result = await run_cli(self.command("move-effects", args))
        structured = {k: v for k, v in result.items() if k != "ok"}
        eff = structured["effects"]
        tags: list[str] = []
        if eff.get("evasion"):
            tags.append("evades check")
        if eff.get("mate"):
            tags.append("checkmate")
        elif eff.get("check"):
            tags.append("check")
        if eff.get("captured_piece"):
            tags.append(f"captures {eff['captured_piece']}")
        if eff.get("king_rook_fork"):
            tags.append("king-rook fork")
        elif eff.get("fork"):
            tags.append(f"fork ({', '.join(eff['fork'])})")
        if eff.get("rook_defense"):
            tags.append(f"rook defense ({' '.join(eff['rook_defense'])})")
        if eff.get("opened_bishop"):
            tags.append(f"opens bishop at {eff['opened_bishop']}")
        if eff.get("exposed"):
            tags.append(f"exposes {', '.join(item['square'] for item in eff['exposed'])}")
        if eff.get("can_take_moved_piece"):
            tags.append("moved piece can be captured")
        summary = ", ".join(tags) if tags else f"gained control on {len(eff.get('gained_control', []))} squares"
        text = f"Effects of {eff['move']} ({eff['moved_piece']}): {summary}."
        return text, structured

    async def inspect_position(self, args: dict[str, Any]) -> Result:
        result = await run_cli(self.command("inspect-position", args))
        structured = {k: v for k, v in result.items() if k != "ok"}
        turn_label = "Black" if structured["turn"] == "b" else "White"
        hands = []
        for side in ("black", "white"):
            counts = structured.get("hands", {}).get(side, {})
            hands.append(f"{side}: " + (" ".join(f"{p}{n if n > 1 else ''}" for p, n in counts.items()) or "none"))
        lines = [
            f"{turn_label} to move (ply {structured['move_number']})"
            + (" [in check]" if structured.get("in_check") else "")
            + f", {structured['legal_move_count']} legal moves.",
            f"SFEN: {structured['sfen']}",
            f"Hands — {'; '.join(hands)}",
            "    9  8  7  6  5  4  3  2  1",
            *structured.get("board_rows", []),
        ]
        if structured.get("applied_moves"):
            lines.append("Played: " + " ".join(step["move"] for step in structured["applied_moves"]))
        return "\n".join(lines), structured

    async def explain_move(self, args: dict[str, Any]) -> Result:
        timeout = max(30.0, int(args.get("think_ms", 450)) / 1000.0 + 30.0)
        result = await run_cli(self.command("explain-move", args), timeout=timeout)
        structured = {k: v for k, v in result.items() if k != "ok"}
        lines = [f"Move {structured['move']} ({structured.get('title', '')}):"]
        for reason in structured.get("reasons", []):
            lines.append(f"  - {reason}")
        if structured.get("reply"):
            lines.append(f"Reply: {structured['reply']}")
        if len(structured.get("moves", [])) > 1:
            lines.append(f"Example line (USI): {' '.join(structured['moves'])}")
        score_text = self._format_score(structured.get("score_after"))
        if score_text:
            lines.append(f"Evaluation after move (mover view): {score_text}")
        return "\n".join(lines), structured

    async def compare_moves(self, args: dict[str, Any]) -> Result:
        timeout = max(30.0, int(args.get("think_ms", 450)) / 1000.0 * 2.0 + 30.0)
        result = await run_cli(self.command("compare-moves", args), timeout=timeout)
        structured = {k: v for k, v in result.items() if k != "ok"}
        lines = [
            f"Engine {structured['engine']}: candidate {structured['best_move']} vs trial {structured['trial_move']} "
            + ("(matches candidate)." if structured["matches_candidate"] else "(differs from candidate).")
        ]
        before = self._format_score(structured.get("score_before"))
        after = self._format_score(structured.get("score_after"))
        if before or after:
            diff = f", diff {structured['score_diff_cp']:+d} cp" if "score_diff_cp" in structured else ""
            lines.append(f"Evaluation (mover view): candidate {before or '?'} / trial {after or '?'}{diff}.")
        if structured.get("defense_comparison"):
            lines.append(f"Defense difference: {structured['defense_comparison']}")
        cand_moves = structured.get("candidate", {}).get("moves", [])
        if cand_moves:
            lines.append(f"Candidate line: {' '.join(cand_moves)}")
        trial_moves = structured.get("trial", {}).get("moves", [])
        if trial_moves:
            lines.append(f"Trial refutation line: {' '.join(trial_moves)}")
        return "\n".join(lines), structured

    async def get_coaching_hint(self, args: dict[str, Any]) -> Result:
        timeout = max(30.0, int(args.get("think_ms", 450)) / 1000.0 + 30.0)
        result = await run_cli(self.command("coaching-hint", args), timeout=timeout)
        structured = {k: v for k, v in result.items() if k != "ok"}
        level = structured["level"]
        lines = [f"Hint level {level}/3 ({structured['engine']}): {structured['hint']}"]
        if structured.get("focus"):
            lines.append(f"Focus squares: {', '.join(structured['focus'])}")
        if level >= 2 and structured.get("piece_hint"):
            origin = f" from {structured['from_square']}" if structured.get("from_square") else (
                " (drop)" if structured.get("is_drop") else ""
            )
            lines.append(f"Piece: {structured.get('piece', '?')}{origin} — {structured['piece_hint']}")
        if level >= 3 and structured.get("move"):
            lines.append(f"Destination: {structured.get('to_square', '?')} (move {structured['move']})")
        return "\n".join(lines), structured
