"""Integration tests for the phase 1 tools (CLI backed) through a real MCP stdio session."""

from __future__ import annotations

import asyncio
import os
from pathlib import Path

import pytest

from conftest import FIXTURES, mcp_session, result_data

pytestmark = pytest.mark.anyio

UNIQUE_1PLY = "7nk/7nn/9/9/9/9/9/9/9 b N 1"
MATE_3PLY = "7k1/9/6L+S1/9/9/9/9/9/9 b 2r2b4g3s4n3l18p 1"


async def _call(session, tool_name, **arguments):
    return result_data(await session.call_tool(tool_name, arguments))


async def test_list_tools_and_resources(server_env):
    async with mcp_session(server_env) as session:
        tools = await session.list_tools()
        names = {t.name for t in tools.tools}
        assert {"convert_kifu", "validate_sfen", "list_engines", "analyze_position", "generate_tsume",
                "verify_tsume", "render_board_image", "get_app_state", "trigger_action"} <= names
        for tool in tools.tools:
            assert tool.description and tool.input_schema["type"] == "object"
            assert tool.annotations is not None
        resources = await session.list_resources()
        assert {str(r.uri) for r in resources.resources} == {
            "shogiboardq://position/current", "shogiboardq://kifu/current",
            "shogiboardq://engines", "shogiboardq://coaching/current"}


async def test_validate_sfen(server_env):
    async with mcp_session(server_env) as session:
        text, data, is_error = await _call(session, "validate_sfen", sfen="startpos")
        assert not is_error
        assert data["valid"] is True
        assert data["turn"] == "b"
        assert data["legal_move_count"] == 30
        assert "Valid" in text

        text, data, is_error = await _call(session, "validate_sfen", sfen="garbage")
        assert not is_error  # invalid SFEN is a normal result, not a tool error
        assert data["valid"] is False and data["errors"]
        assert "Invalid" in text


async def test_input_validation_is_reported_as_error(server_env):
    async with mcp_session(server_env) as session:
        text, data, is_error = await _call(session, "validate_sfen")  # missing required argument
        assert is_error
        assert "sfen" in text


async def test_convert_kifu_from_file_and_text(server_env, tmp_path):
    # Text input is handed to the CLI as a temporary file; none may be left behind, even on errors.
    temp_dir = tmp_path / "tmp"
    temp_dir.mkdir()
    async with mcp_session(dict(server_env, TMPDIR=str(temp_dir))) as session:
        text, data, is_error = await _call(session, "convert_kifu", input_path=str(FIXTURES / "test_basic.kif"), output_format="usi")
        assert not is_error, text
        assert data["ply_count"] == 7
        assert data["usi_moves"][:2] == ["7g7f", "3c3d"]
        assert data["text"].startswith("position startpos moves 7g7f 3c3d")
        assert data["truncated"] is False
        assert data["is_hirate"] is True and "from the initial position" in text
        assert data["has_branches"] is False and data["variations_dropped"] is False

        # Only an output format that cannot hold the variations reports the main line alone.
        for output_format, dropped in (("csa", True), ("usi", True), ("kif", False), ("jkf", False), ("usen", False)):
            text, data, is_error = await _call(session, "convert_kifu", input_path=str(FIXTURES / "test_branch.kif"),
                                               output_format=output_format)
            assert not is_error, text
            assert data["has_branches"] is True
            assert data["variations_dropped"] is dropped, output_format
            assert ("only the main line" in text) is dropped, text
            assert ("変化：" in data["text"]) is (output_format == "kif")

        # A file whose extension means another format could not be read back.
        text, data, is_error = await _call(session, "convert_kifu", input_path=str(FIXTURES / "test_basic.kif"),
                                           output_format="usi", output_path=str(tmp_path / "mismatch.kif"))
        assert is_error and "invalid_argument" in text and "means kif" in text

        # What the output format cannot hold is reported, not silently dropped.
        annotated = "手合割：平手\n手数----指手---------消費時間--\n   1 ７六歩(77)   ( 0:01/00:00:01)\n*コメント\n&しおり\n"
        text, data, is_error = await _call(session, "convert_kifu", text=annotated, output_format="usen")
        assert not is_error, text
        assert data["lost"] == ["times", "comments", "bookmarks"] and "Not written in USEN" in text
        text, data, is_error = await _call(session, "convert_kifu", text=annotated, output_format="kif")
        assert not is_error, text
        assert data["lost"] == [] and "Not written" not in text

        handicap = "position sfen lnsgkgsn1/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL w - 1 moves 3c3d"
        text, data, is_error = await _call(session, "convert_kifu", text=handicap, output_format="kif")
        assert not is_error, text
        assert data["is_hirate"] is False
        assert data["initial_sfen"] in text and "initial position" not in text

        csa_text = "V2.2\nN+Sente\nN-Gote\nPI\n+\n+7776FU\n-3334FU\n%TORYO\n"
        out = tmp_path / "converted.kif"
        text, data, is_error = await _call(session, "convert_kifu", text=csa_text, output_format="kif", output_path=str(out))
        assert not is_error, text
        assert data["input_format"] == "csa"
        assert data["output_path"] == str(out)
        assert out.exists()

        # existing output without overwrite -> error
        text, data, is_error = await _call(session, "convert_kifu", text=csa_text, output_format="kif", output_path=str(out))
        assert is_error and "overwrite" in text

        # relative output path -> error from the path policy
        text, data, is_error = await _call(session, "convert_kifu", text=csa_text, output_format="kif", output_path="relative.kif")
        assert is_error and "absolute" in text

        text, data, is_error = await _call(session, "convert_kifu", text="position startpos moves 7g7f 3c3d 2g2f", output_format="sfen", max_chars=1000)
        assert not is_error
        assert len(data["sfens"]) == 4
    assert not list(temp_dir.glob("shogiboardq-mcp-*"))


async def test_list_engines_and_resource(server_env):
    async with mcp_session(server_env) as session:
        text, data, is_error = await _call(session, "list_engines")
        assert not is_error
        names = {e["name"] for e in data["engines"]}
        if os.environ.get("SHOGIBOARDQ_TEST_USI_ENGINE"):
            assert "TestUsi" in names
        resource = await session.read_resource("shogiboardq://engines")  # type: ignore[arg-type]
        assert resource.contents and resource.contents[0].mime_type == "application/json"


async def test_render_board_image(server_env, tmp_path):
    async with mcp_session(server_env) as session:
        out = tmp_path / "board.png"
        text, data, is_error = await _call(session, "render_board_image", sfen="startpos", output_path=str(out), last_move="7g7f", square_size=30)
        assert not is_error, text
        assert Path(data["output_path"]) == out and out.stat().st_size > 1000
        assert data["width"] > 270 and data["height"] > 270


async def test_render_board_image_follows_app_language(server_env, tmp_path):
    """Labels such as the turn badge and the rank letters follow the language set in ShogiBoardQ."""
    images = {}
    for language in ("ja_JP", "en", "en"):
        config = tmp_path / f"config-{language}"
        (config / "ShogiBoardQ").mkdir(parents=True, exist_ok=True)
        (config / "ShogiBoardQ" / "ShogiBoardQ.ini").write_text(f"[%General]\nlanguage={language}\n", encoding="utf-8")
        env = dict(server_env, XDG_CONFIG_HOME=str(config), SHOGIBOARDQ_CONFIG_HOME=str(config))
        out = tmp_path / f"board-{language}-{len(images)}.png"
        async with mcp_session(env) as session:
            text, _data, is_error = await _call(session, "render_board_image", sfen="startpos", output_path=str(out),
                                                square_size=30)
        assert not is_error, text
        images.setdefault(language, []).append(out.read_bytes())
    assert images["en"][0] == images["en"][1]  # deterministic for the same language
    assert images["en"][0] != images["ja_JP"][0]  # "Turn" and ranks a-i instead of 手番 and 一-九


async def test_analysis_job(server_env):
    if not os.environ.get("SHOGIBOARDQ_TEST_USI_ENGINE"):
        pytest.skip("SHOGIBOARDQ_TEST_USI_ENGINE is not set")
    async with mcp_session(server_env) as session:
        text, data, is_error = await _call(session, "analyze_position", engine="TestUsi", sfen="startpos", moves=["7g7f"], seconds=2, multipv=2)
        assert not is_error, text
        job_id = data["job_id"]
        assert data["state"] == "running"

        for _ in range(60):
            text, status, is_error = await _call(session, "analysis_result", job_id=job_id, max_pv_moves=3)
            assert not is_error, text
            if status["state"] != "running":
                break
            await asyncio.sleep(0.25)
        assert status["state"] == "finished", text
        assert status["bestmove"]
        assert status["lines"] and all(len(line["pv"]) <= 3 for line in status["lines"])
        assert status["partial"] is False

        text, jobs, _ = await _call(session, "list_jobs")
        assert any(j["job_id"] == job_id for j in jobs["jobs"])

        text, data, is_error = await _call(session, "analyze_position", engine="NoSuchEngine", seconds=1)
        assert is_error and "Unknown engine" in text


async def test_mate_and_verify(server_env):
    if not os.environ.get("SHOGIBOARDQ_TEST_MATE_ENGINE"):
        pytest.skip("SHOGIBOARDQ_TEST_MATE_ENGINE is not set")
    async with mcp_session(server_env) as session:
        text, data, is_error = await _call(session, "search_mate", engine="TestMate", sfen=MATE_3PLY, seconds=5)
        assert not is_error, text
        job_id = data["job_id"]
        for _ in range(80):
            text, status, is_error = await _call(session, "mate_status", job_id=job_id)
            assert not is_error, text
            if status["state"] != "running":
                break
            await asyncio.sleep(0.25)
        assert status["state"] == "finished", text
        assert status["status"] == "mate"
        assert status["pv"] == ["3c3b+", "2a1a", "3b2b"]

        # Like the application, a problem without the attacker's king is searched with the attacker to move
        # even when the SFEN gives the other side (audit 2026-11-01 F16).
        text, data, is_error = await _call(session, "search_mate", engine="TestMate",
                                           sfen=MATE_3PLY.replace(" b ", " w "), seconds=5)
        assert not is_error, text
        job_id = data["job_id"]
        for _ in range(80):
            text, status, is_error = await _call(session, "mate_status", job_id=job_id)
            assert not is_error, text
            if status["state"] != "running":
                break
            await asyncio.sleep(0.25)
        assert status["state"] == "finished", text
        assert status["status"] == "mate" and status["pv"] == ["3c3b+", "2a1a", "3b2b"], status

        text, data, is_error = await _call(session, "verify_tsume", engine="TestMate", sfen=UNIQUE_1PLY, target_moves=1, timeout_seconds=10)
        assert not is_error, text
        assert data["status"] == "unique" and data["pv"] == ["N*2c"]

        text, data, is_error = await _call(session, "verify_tsume", engine="TestMate", sfen=MATE_3PLY, target_moves=3,
                                           timeout_seconds=10, allow_final_move_alternatives=False)
        assert not is_error, text
        assert data["status"] == "multiple"


async def test_verify_tsume_puts_the_attacker_on_move(server_env):
    """The same problem SFEN works for search_mate and verify_tsume, whichever side it says is to move."""
    if not os.environ.get("SHOGIBOARDQ_TEST_MATE_ENGINE"):
        pytest.skip("SHOGIBOARDQ_TEST_MATE_ENGINE is not set")
    async with mcp_session(server_env) as session:
        text, data, is_error = await _call(session, "verify_tsume", engine="TestMate", sfen=UNIQUE_1PLY.replace(" b ", " w "),
                                           target_moves=1, timeout_seconds=10)
        assert not is_error, text
        assert data["status"] == "unique" and data["sfen"] == UNIQUE_1PLY


async def test_verify_tsume_accepts_every_length_generate_tsume_can_make(server_env):
    if not os.environ.get("SHOGIBOARDQ_TEST_MATE_ENGINE"):
        pytest.skip("SHOGIBOARDQ_TEST_MATE_ENGINE is not set")
    async with mcp_session(server_env) as session:
        text, _, is_error = await _call(session, "verify_tsume", engine="TestMate", sfen=UNIQUE_1PLY, target_moves=41, timeout_seconds=1)
        assert "between" not in text, text


async def test_generate_tsume_engine_failure_is_a_failed_job(server_env):
    """The CLI reports a failed engine as the last event, so the job does not read as finished."""
    async with mcp_session(server_env) as session:
        text, data, is_error = await _call(session, "generate_tsume", engine="TestBroken", target_moves=1, max_positions=1, timeout_ms=2000)
        if is_error:
            assert "engine_error" in text, text
            return
        for _ in range(100):
            text, status, is_error = await _call(session, "tsume_generation_status", job_id=data["job_id"])
            assert not is_error, text
            if status["state"] != "running":
                break
            await asyncio.sleep(0.1)
        assert status["state"] == "failed", text


async def test_generate_tsume_and_stop(server_env):
    if not os.environ.get("SHOGIBOARDQ_TEST_MATE_ENGINE"):
        pytest.skip("SHOGIBOARDQ_TEST_MATE_ENGINE is not set")
    async with mcp_session(server_env) as session:
        text, data, is_error = await _call(session, "generate_tsume", engine="TestMate", target_moves=1, max_positions=1, timeout_ms=2000)
        assert not is_error, text
        job_id = data["job_id"]
        for _ in range(240):
            text, status, is_error = await _call(session, "tsume_generation_status", job_id=job_id)
            assert not is_error, text
            if status["state"] != "running":
                break
            await asyncio.sleep(0.5)
        assert status["state"] == "finished", text
        assert status["found"] == 1 and len(status["positions"]) == 1
        assert status["positions"][0]["pv"]

        # start a longer job and stop it
        text, data, is_error = await _call(session, "generate_tsume", engine="TestMate", target_moves=7, max_positions=50, timeout_ms=2000)
        assert not is_error, text
        job_id = data["job_id"]
        await asyncio.sleep(1.0)
        text, status, is_error = await _call(session, "stop_tsume_generation", job_id=job_id)
        assert not is_error, text
        assert status["state"] == "stopped"
        text, data, is_error = await _call(session, "cancel_job", job_id=job_id)
        assert not is_error and data["state"] == "stopped"

        text, data, is_error = await _call(session, "generate_tsume", engine="TestMate", target_moves=2)
        assert is_error and "odd" in text


async def test_list_registered_engines_redaction_and_callers(monkeypatch):
    import json
    from shogiboardq_mcp import cli_backend, completions, resources
    from shogiboardq_mcp.app_client import AppClient
    from shogiboardq_mcp.jobs import JobManager

    sample = {
        "engines": [
            {"name": "Shidare", "author": "Author", "path": "/secret/bin/shidare", "exists": True},
        ]
    }
    calls: list[list[str]] = []

    async def _fake_runner(args: list[str]) -> dict:
        calls.append(args)
        return sample

    monkeypatch.delenv("SHOGIBOARDQ_ALLOW_UNRESTRICTED_UI", raising=False)
    restricted = await cli_backend.list_registered_engines(runner=_fake_runner)
    assert calls[-1] == ["list-engines"]
    assert restricted == [{"name": "Shidare", "author": "Author", "exists": True}]

    monkeypatch.setenv("SHOGIBOARDQ_ALLOW_UNRESTRICTED_UI", "1")
    unrestricted = await cli_backend.list_registered_engines(runner=_fake_runner)
    assert unrestricted == sample["engines"]

    # Explicit unrestricted flag overrides environment variable.
    assert await cli_backend.list_registered_engines(unrestricted=False, runner=_fake_runner) == restricted

    # resources.py and completions.py honor module-level run_cli monkeypatching via list_registered_engines.
    monkeypatch.delenv("SHOGIBOARDQ_ALLOW_UNRESTRICTED_UI", raising=False)
    monkeypatch.setattr(resources, "run_cli", _fake_runner)
    text, mime = await resources.read_text_resource("shogiboardq://engines", client=AppClient(), jobs=JobManager())
    assert mime == "application/json"
    parsed = json.loads(text)
    assert parsed == [{"name": "Shidare", "author": "Author", "exists": True}]

    monkeypatch.setattr(completions, "run_cli", _fake_runner)
    assert await completions._engine_names(include_builtin=True) == ["builtin", "Shidare"]
    assert await completions._engine_names(include_builtin=False) == ["Shidare"]
