#!/usr/bin/env python3
"""CTest wrapper verifying C++/Rust P2P schema generated files match protocol/schema.json."""

from pathlib import Path
import subprocess
import sys

REPO_ROOT = Path(__file__).resolve().parent.parent
SCRIPT = REPO_ROOT / "scripts" / "generate_p2p_schema.py"
raise SystemExit(subprocess.call([sys.executable, str(SCRIPT), "--check"]))
