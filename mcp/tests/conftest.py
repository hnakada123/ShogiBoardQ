"""Shared fixtures: an isolated ShogiBoardQ config with test engines, and an MCP client session.

Environment variables (set by CTest, or manually when running pytest directly):

* ``SHOGIBOARDQ_CLI``              built ``shogiboardq-cli`` (tests needing it are skipped otherwise)
* ``SHOGIBOARDQ_EXECUTABLE``       built ``ShogiBoardQ`` (phase 2 tests)
* ``SHOGIBOARDQ_TEST_USI_ENGINE``  a USI engine for analysis (Shidare)
* ``SHOGIBOARDQ_TEST_MATE_ENGINE`` a ``go mate`` engine (mock_mate_engine)
"""

from __future__ import annotations

import shutil
import asyncio
import os
import sys
import tempfile
from contextlib import asynccontextmanager
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[2]
FIXTURES = REPO_ROOT / "tests" / "fixtures"
PACKAGE_DIR = Path(__file__).resolve().parents[1]

sys.path.insert(0, str(PACKAGE_DIR))

# The short temporary directory made by pytest_configure (removed when every test passed).
_SHORT_BASETEMP = pytest.StashKey[Path]()

WINDOWS = sys.platform.startswith("win")


def ini_path(path: str | Path) -> str:
    """A path as written into ShogiBoardQ.ini. QSettings reads a backslash as an escape, so a Windows
    path keeps only forward slashes (which Qt accepts on Windows too)."""
    return Path(path).as_posix()


def write_python_program(path: Path, source: str) -> Path:
    """Make a Python program (a fake USI engine or app) that ShogiBoardQ starts by its path alone, and
    return the path to register. POSIX runs the script itself; Windows cannot start a script by its
    path, so it is wrapped in the launcher exe that pip uses for console scripts (distlib). The
    launcher ends the Python process when it is killed."""
    if not WINDOWS:
        path.write_text("#!/usr/bin/env python3\n" + source, encoding="utf-8")
        path.chmod(0o700)
        return path
    try:
        from pip._vendor.distlib.scripts import ScriptMaker
    except ImportError:
        pytest.skip("pip (its distlib script launcher) is required for fake programs on Windows")
    source_dir = path.parent / f"{path.name}.source"
    source_dir.mkdir()
    (source_dir / path.name).write_text("#!python\n" + source, encoding="utf-8")
    maker = ScriptMaker(str(source_dir), str(path.parent), add_launchers=True)
    maker.executable = sys.executable
    made = maker.make(path.name)
    assert len(made) == 1 and made[0].endswith(".exe"), made
    return Path(made[0])


@pytest.hookimpl(tryfirst=True)
def pytest_configure(config):
    # The tests put the app's automation socket in tmp_path. Under the macOS temporary directory
    # (/var/folders/...) that path is longer than the app can listen on (max_socket_path_bytes, 95 on
    # macOS), so every GUI test timed out. Use a short private directory there instead, unless
    # --basetemp was given. This runs before pytest reads --basetemp for tmp_path_factory.
    if sys.platform != "darwin" or config.option.basetemp:
        return
    short = Path(tempfile.mkdtemp(prefix="sbq-", dir="/tmp"))
    config.stash[_SHORT_BASETEMP] = short
    config.option.basetemp = str(short / "t")


def pytest_sessionfinish(session, exitstatus):
    short = session.config.stash.get(_SHORT_BASETEMP, None)
    if short is not None and exitstatus == 0:
        shutil.rmtree(short, ignore_errors=True)


@pytest.fixture(scope="session", autouse=True)
def _isolated_app_folders(tmp_path_factory):
    """Point every ShogiBoardQ and shogiboardq-cli that a test starts with this process's environment (including the
    app that AppClient launches by itself when nothing answers on the socket) at scratch settings, data and cache
    folders. Without this such an app writes the user's own ShogiBoardQ.ini, and AppClient could find the user's
    running app through the endpoint file in their settings folder. Tests that need other folders set them as before."""
    root = tmp_path_factory.mktemp("app-home")
    with pytest.MonkeyPatch.context() as patch:
        for kind in ("config", "data", "cache"):
            folder = root / kind
            folder.mkdir()
            patch.setenv(f"SHOGIBOARDQ_{kind.upper()}_HOME", str(folder))
        # The app's default socket is in the runtime location. On Linux server_env moves it with XDG_RUNTIME_DIR, and on
        # Windows each app makes a new pipe name, found through the endpoint file in the settings folder. Qt on macOS
        # ignores XDG_RUNTIME_DIR: the default socket is ~/Library/Application Support/shogiboardq/automation.sock, in
        # the user's own data folder (the disk ignores case), where a test app would listen and a test could reach
        # the user's running app. Tests that pick their own socket still set it.
        if sys.platform == "darwin":
            patch.setenv("SHOGIBOARDQ_AUTOMATION_SOCKET", str(root / "automation.sock"))
        else:
            patch.delenv("SHOGIBOARDQ_AUTOMATION_SOCKET", raising=False)
        yield root


@pytest.fixture(scope="session")
def anyio_backend():
    return "asyncio"


def _executable(env_name: str) -> Path | None:
    raw = os.environ.get(env_name)
    if not raw:
        return None
    path = Path(raw)
    return path if path.exists() else None


@pytest.fixture(scope="session")
def cli_path() -> Path:
    cli = _executable("SHOGIBOARDQ_CLI")
    if cli is None:
        pytest.skip("SHOGIBOARDQ_CLI is not set or does not exist (build ShogiBoardQ first)")
    return cli


@pytest.fixture(scope="session")
def app_path() -> Path:
    app = _executable("SHOGIBOARDQ_EXECUTABLE")
    if app is None:
        pytest.skip("SHOGIBOARDQ_EXECUTABLE is not set or does not exist")
    return app


@pytest.fixture(scope="session")
def test_config(tmp_path_factory) -> Path:
    """A scratch config home (XDG_CONFIG_HOME and SHOGIBOARDQ_CONFIG_HOME) registering the test engines."""
    root = tmp_path_factory.mktemp("config")
    cfg = root / "ShogiBoardQ"
    cfg.mkdir()
    engines = []
    usi = _executable("SHOGIBOARDQ_TEST_USI_ENGINE")
    mate = _executable("SHOGIBOARDQ_TEST_MATE_ENGINE")
    if usi:
        engines.append(("TestUsi", usi))
    if mate:
        engines.append(("TestMate", mate))
    # A program that is not a USI engine and exits at once
    broken = shutil.which("false")
    if WINDOWS:
        broken = write_python_program(root / "broken-engine", "raise SystemExit(1)\n")
    if broken:
        engines.append(("TestBroken", broken))
    lines = ["[Engines]", f"size={len(engines)}"]
    for i, (name, path) in enumerate(engines, start=1):
        lines += [f"{i}\\name={name}", f"{i}\\path={ini_path(path)}", f"{i}\\author=test"]
    lines += ["", "[General]", "mainWindowSize=@Size(1280 800)", ""]
    (cfg / "ShogiBoardQ.ini").write_text("\n".join(lines), encoding="utf-8")
    return root


@pytest.fixture(scope="session")
def server_env(_isolated_app_folders, cli_path: Path, test_config: Path, tmp_path_factory) -> dict[str, str]:
    env = dict(os.environ)
    env["SHOGIBOARDQ_CLI"] = str(cli_path)
    env["XDG_CONFIG_HOME"] = str(test_config)
    env["SHOGIBOARDQ_CONFIG_HOME"] = str(test_config)
    # Qt ignores XDG_* on macOS and Windows; ShogiBoardQ's own variables isolate data and cache everywhere.
    env["SHOGIBOARDQ_DATA_HOME"] = str(tmp_path_factory.mktemp("data"))
    env["SHOGIBOARDQ_CACHE_HOME"] = str(tmp_path_factory.mktemp("cache"))
    env["XDG_RUNTIME_DIR"] = str(tmp_path_factory.mktemp("runtime"))
    env["QT_QPA_PLATFORM"] = "offscreen"
    # Existing UI integration scenarios intentionally exercise full GUI permissions.
    env["SHOGIBOARDQ_ALLOW_UNRESTRICTED_UI"] = "1"
    # GUI scenarios (including those creating their own config) locate Japanese labels.
    env["LC_ALL"] = "ja_JP.UTF-8"
    env["LANGUAGE"] = "ja_JP"
    env["SHOGIBOARDQ_ALLOWED_DIRS"] = os.pathsep.join([str(tmp_path_factory.getbasetemp()), str(REPO_ROOT / "tests")])
    env["SHOGIBOARDQ_OUTPUT_DIR"] = str(tmp_path_factory.mktemp("output"))
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    # SHOGIBOARDQ_AUTOMATION_SOCKET is as _isolated_app_folders left it (the user's own value is never used).
    app = _executable("SHOGIBOARDQ_EXECUTABLE")
    if app:
        env["SHOGIBOARDQ_EXECUTABLE"] = str(app)
    else:
        env.pop("SHOGIBOARDQ_EXECUTABLE", None)
    return env


@asynccontextmanager
async def mcp_session(env: dict[str, str]):
    from mcp import ClientSession, StdioServerParameters
    from mcp.client.stdio import stdio_client

    params = StdioServerParameters(command=sys.executable, args=["-m", "shogiboardq_mcp"], env=env, cwd=str(PACKAGE_DIR))
    async with stdio_client(params) as (read, write):
        async with ClientSession(read, write) as session:
            await session.initialize()
            yield session


def result_data(result):
    """Return (text, structured, is_error) from a CallToolResult."""
    text = "\n".join(c.text for c in result.content if getattr(c, "type", "") == "text")
    return text, result.structured_content, bool(result.is_error)


async def game_result(session, text: str, timeout: float = 8.0) -> str:
    """Wait for the result panel above the game record (it replaces the end-of-game dialog) and return its text."""
    loop = asyncio.get_running_loop()
    deadline = loop.time() + timeout
    while True:
        _, content, error = result_data(await session.call_tool(
            "get_widget_text", {"target": "main", "widget": "gameResultDetail"}))
        shown = "" if error else content["widgets"][0].get("text", "")
        if text in shown:
            return shown
        assert loop.time() < deadline, f"game result {text!r} did not appear (shown: {shown!r})"
        await asyncio.sleep(0.05)


async def message_box(session, text: str, timeout: float = 8.0, window_class: str = "QMessageBox") -> str:
    """Wait for a QMessageBox (or another ``window_class``) whose texts contain ``text`` and return its selector.

    Message boxes have no object name, and Qt on macOS ignores their window titles,
    so find them by class and text, and address them by selector instead of title.
    """
    loop = asyncio.get_running_loop()
    deadline = loop.time() + timeout
    while True:
        _, dialogs, _ = result_data(await session.call_tool("list_dialogs", {}))
        for window in (dialogs or {}).get("windows", []):
            if window["class"] != window_class:
                continue
            # The box may close between the two calls; then keep waiting.
            _, content, error = result_data(await session.call_tool("get_widget_text", {"target": window["selector"]}))
            if not error and text in str(content):
                return window["selector"]
        assert loop.time() < deadline, f"No {window_class} containing {text!r}: {dialogs}"
        await asyncio.sleep(0.05)
