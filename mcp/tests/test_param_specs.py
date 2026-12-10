"""The MCP tool schemas come from the parameter tables of shogiboardq-cli and the automation API.

``shogiboardq-cli describe`` prints the C++ tables (CliCommandSpecs, AutomationMethodSpecs) as JSON Schema and
``shogiboardq_mcp/specs.json`` is that output saved with the package. The tools that pass their arguments on
build their input schemas from it via ``tooldefs.TOOL_SPECS``, so the only thing that can drift is the saved file.
"""
from __future__ import annotations

import json
import re
from pathlib import Path

import pytest

from shogiboardq_mcp import specs
from shogiboardq_mcp.tooldefs import ALL_TOOLS, TOOL_SPECS

PACKAGE_DIR = Path(__file__).resolve().parents[1] / "shogiboardq_mcp"

# Derived directly from TOOL_SPECS so adding a tool never requires duplicating this table.
BUILT_ON = {
    name: (spec.op_kind, spec.op_name, spec.dropped)
    for name, spec in TOOL_SPECS.items()
    if spec.op_kind is not None and spec.op_name is not None
}
COMPARED = ("type", "enum", "default", "minimum", "maximum", "minItems", "maxItems", "pattern")


def test_specs_json_is_current(cli_path: Path):
    # After changing a C++ table, regenerate it: python3 -m shogiboardq_mcp.specs /path/to/shogiboardq-cli
    assert specs.dumps(specs.generate(str(cli_path))) == specs.SPECS_PATH.read_text(encoding="utf-8"), \
        "shogiboardq_mcp/specs.json is out of date"


def _tool(name: str) -> dict:
    return next(t for t in ALL_TOOLS if t.name == name).input_schema


@pytest.mark.parametrize("tool", sorted(BUILT_ON))
def test_tools_expose_the_operation_parameters(tool):
    kind, operation, dropped = BUILT_ON[tool]
    expected = specs.operation(kind, operation)
    schema = _tool(tool)
    for name, prop in expected["properties"].items():
        if name in dropped:
            assert name not in schema["properties"], f"{tool} exposes {name}"
            continue
        mine = schema["properties"][name]
        # A tool may narrow a range (verify_tsume waits for the call) but not change the type or the default
        for key in ("type", "enum", "default", "pattern"):
            assert mine.get(key) == prop.get(key), f"{tool}.{name} {key}"
        if "minimum" in prop:
            assert prop["minimum"] <= mine["minimum"] <= mine["maximum"] <= prop["maximum"], f"{tool}.{name} range"
    assert set(expected.get("required", [])) - dropped == set(schema.get("required", []))


def test_every_called_method_and_command_exists():
    # Automation methods called by the MCP handlers (directly or via TOOL_SPECS proxies),
    # and CLI commands they run, are in the tables.
    sources = "".join(p.read_text(encoding="utf-8") for p in PACKAGE_DIR.glob("handlers_*.py"))
    loaded = json.loads(specs.SPECS_PATH.read_text(encoding="utf-8"))
    for spec in TOOL_SPECS.values():
        if spec.op_kind is not None and spec.op_name is not None:
            assert spec.op_name in loaded[spec.op_kind], (spec.op_kind, spec.op_name)
    for method in set(re.findall(r'client\.call(?:_queued)?\("([a-zA-Z]+\.[a-zA-Z]+)"', sources)):
        assert method in loaded["method"], method
    for command in set(re.findall(r'\bcommand\("([a-z-]+)"', sources)):
        assert command in loaded["command"], command
    # The job manager adds --stdin-control to the commands it runs as jobs
    for command in ("analyze", "analyze-kifu", "mate", "generate-tsume"):
        assert "stdin_control" in loaded["command"][command]["properties"], command
    # CLI-only commands not exposed by MCP are intentionally excluded from specs.json
    for excluded in specs.EXCLUDED_COMMANDS:
        assert excluded not in loaded["command"], excluded


def test_mcp_only_output_fields_stay_in_tooldefs():
    # C++ output schemas describe raw CLI/automation output; MCP-added truncation flags are layered in tooldefs.
    cli_convert_out = specs.output_schema("command", "convert-kifu")["properties"]
    assert "line_count" in cli_convert_out
    assert not ({"truncated", "moves_truncated", "free_text_truncated"} & set(cli_convert_out))
    mcp_convert_out = TOOL_SPECS["convert_kifu"].tool.output_schema["properties"]
    assert {"line_count", "truncated", "moves_truncated", "free_text_truncated"} <= set(mcp_convert_out)

    app_kifu_out = specs.output_schema("method", "kifu.get")["properties"]
    assert "line" in app_kifu_out
    assert "free_text_truncated" not in app_kifu_out
    mcp_kifu_out = TOOL_SPECS["get_kifu"].tool.output_schema["properties"]
    assert {"line", "free_text_truncated"} <= set(mcp_kifu_out)

    widget_out = specs.output_schema("method", "widget.text")["properties"]
    assert {"window", "widgets"} <= set(widget_out)
