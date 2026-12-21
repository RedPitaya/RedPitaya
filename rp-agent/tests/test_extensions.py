"""Extensions (core/extensions.py): board tools and MCP tools from a JSON file, on the mock board."""

from __future__ import annotations

import json

import pytest

from conftest import GOLDEN_DIR, Harness, make_server
from rp_agent.core import config as cfg
from rp_agent.core import extensions, safety
from rp_agent.core import golden as golden_mod
from rp_agent.core.runs import RunStore  # noqa: F401 - used through make_server
from rp_agent.drivers.tools import apply_extensions
from rp_agent.mock.transport import MockTransport

MODEL = "STEM_125_14_v1_1"


@pytest.fixture
def ext_golden():
    """A golden set of its own (extensions add to it) and no extension tools left after the test."""
    g = golden_mod.load(GOLDEN_DIR)
    yield g
    safety.clear_extra_tools()


def write_ext(tmp_path, specs=None, tools=None, **extra):
    """An extension with rp-demo: the --describe of rp-spectrum under another name."""
    d = json.loads((GOLDEN_DIR / "rp-spectrum" / f"{MODEL}.json").read_text())
    d["tool"] = "rp-demo"
    (tmp_path / "rp-demo.json").write_text(json.dumps(d))
    doc = {"schema": extensions.SCHEMA, "name": "demo",
           "tools": tools if tools is not None else [{"tool": "rp-demo", "describe": "rp-demo.json"}],
           "board_specs": specs if specs is not None else [
               {"name": "rp_demo_spectrum", "tool": "rp-demo", "description": "Demo spectrum.",
                "run": True, "files": True, "file_stem": "demo", "default_format": "csv"}],
           **extra}
    path = tmp_path / "ext.json"
    path.write_text(json.dumps(doc))
    return path


def harness(golden, tmp_path, path):
    specs = apply_extensions([extensions.load(path)], golden)
    server, boards = make_server(golden, MockTransport(golden, MODEL), runs_root=tmp_path / "runs",
                                 extra_specs=specs)
    h = Harness(server)
    h.tools = server.tools_obj
    return h


def test_extension_tool_end_to_end(ext_golden, tmp_path):
    h = harness(ext_golden, tmp_path, write_ext(tmp_path))
    names = {t.name for t in h.server.tools()}
    assert "rp_demo_spectrum" in names and "rp_acq_capture" in names
    assert "rp-demo" in safety.board_tools()

    info = h.call("rp_board_info", {"board": "rp30"})["result"]
    assert info["structuredContent"]["tools"]["rp-demo"]["available"] is True

    r = h.call("rp_demo_spectrum", {"board": "rp30"}, 2)["result"]
    assert not r["isError"], r
    files = r["structuredContent"]["run"]["files"]
    assert files and files[0]["verified"] and files[0]["name"] == "demo.csv"

    hp = h.call("rp_help", {"tool": "rp_demo_spectrum"}, 3)["result"]
    assert not hp["isError"] and hp["structuredContent"]["tool"] == "rp_demo_spectrum"
    hp = h.call("rp_help", {"tool": "rp-demo"}, 4)["result"]
    assert not hp["isError"]


def test_missing_extension_tool_says_install(ext_golden, tmp_path):
    path = write_ext(tmp_path)
    specs = apply_extensions([extensions.load(path)], ext_golden)
    t = MockTransport(ext_golden, MODEL, {"rp-demo": "missing"})
    server, _ = make_server(ext_golden, t, extra_specs=specs)
    h = Harness(server)
    info = h.call("rp_board_info", {"board": "rp30"})["result"]["structuredContent"]
    assert info["tools"]["rp-demo"]["available"] is False
    assert "/opt/redpitaya/bin" in info["tools"]["rp-demo"]["reason"]
    r = h.call("rp_demo_spectrum", {"board": "rp30"}, 2)["result"]
    assert r["isError"] and r["structuredContent"]["error"]["name"] == "E_UNSUPPORTED"


def test_without_extension_the_tool_is_not_run(ext_golden):
    with pytest.raises(ValueError):
        safety.check_tool("rp-demo")


@pytest.mark.parametrize("change, message", [
    ({"schema": "x"}, "not rp-agent-extension/1"),
    ({"name": ""}, "no name"),
    ({"tools": [{"tool": "-x"}]}, "not a tool name"),
    ({"tools": [{"tool": "rp-demo", "describe": "nope.json"}]}, "describe"),
    ({"tools": [{"tool": "other", "describe": "rp-demo.json"}]}, "is not the --describe of other"),
    ({"board_specs": []}, "no board_specs"),
    ({"board_specs": [{"name": "demo", "tool": "rp-demo", "description": "d"}]}, "must match"),
    ({"board_specs": [{"name": "rp_demo", "tool": "rp-other", "description": "d"}]}, "not in the tools"),
    ({"board_specs": [{"name": "rp_demo", "tool": "rp-demo", "description": "d", "shell": "x"}]}, "unknown field"),
    ({"board_specs": [{"name": "rp_demo", "tool": "rp-demo", "description": "d", "run": "yes"}]}, "must be bool"),
    ({"board_specs": [{"name": "rp_demo", "tool": "rp-demo"}]}, "no description"),
])
def test_bad_extension_files(tmp_path, change, message):
    path = write_ext(tmp_path)
    doc = json.loads(path.read_text())
    doc.update(change)
    path.write_text(json.dumps(doc))
    with pytest.raises(extensions.ExtensionError, match=message):
        extensions.load(path)


@pytest.mark.parametrize("tools, specs, message", [
    ([{"tool": "rp-acquire"}], [{"name": "rp_demo", "tool": "rp-acquire", "description": "d"}], "ecosystem tool"),
    (None, [{"name": "rp_acq_capture", "tool": "rp-demo", "description": "d"}], "tool of the server"),
    (None, [{"name": "rp_help", "tool": "rp-demo", "description": "d"}], "tool of the server"),
])
def test_extension_cannot_replace(ext_golden, tmp_path, tools, specs, message):
    path = write_ext(tmp_path, specs=specs, tools=tools)
    with pytest.raises(extensions.ExtensionError, match=message):
        apply_extensions([extensions.load(path)], ext_golden)


def test_two_extensions_same_tool(ext_golden, tmp_path):
    a = write_ext(tmp_path)
    (tmp_path / "b").mkdir()
    b = write_ext(tmp_path / "b", specs=[{"name": "rp_demo_b", "tool": "rp-demo", "description": "d"}])
    with pytest.raises(extensions.ExtensionError, match="also in"):
        apply_extensions([extensions.load(a), extensions.load(b)], ext_golden)


def test_config_extensions(tmp_path):
    c = cfg.from_dict({"extensions": ["~/x.json", "/y.json"]})
    assert [p.name for p in c.extensions] == ["x.json", "y.json"] and c.extensions[0].is_absolute()
    with pytest.raises(ValueError):
        cfg.from_dict({"extensions": "x.json"})
