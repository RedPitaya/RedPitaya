"""The schema generator on every golden --describe (34 models x tools)."""

from __future__ import annotations

import json

import pytest

from conftest import GOLDEN_DIR
from rp_agent.core import golden as golden_mod
from rp_agent.core.schemas import ArgumentError, build_tool
from rp_agent.mcp.schema import validate
from rp_agent.mock.transport import synth_result

_G = golden_mod.load(GOLDEN_DIR)
CASES = [(t, m["model_enum"]) for m in _G.models() for t in _G.tools()
         if _G.describe_path(t, m["model_enum"]) is not None]
# A model-independent file is the same for every model: test it once.
CASES = sorted({(t, m if (GOLDEN_DIR / t).is_dir() else "-") for t, m in CASES})
BANNED = {"$ref", "oneOf", "anyOf", "allOf", "not", "if", "then", "else", "dependentRequired", "$defs"}


def _describe(tool, model):
    return _G.describe(tool, model if model != "-" else golden_mod.BASELINE_MODEL)


def _walk(schema, depth=0):
    yield schema, depth
    for p in schema.get("properties", {}).values():
        yield from _walk(p, depth + 1)
    if isinstance(schema.get("items"), dict):
        yield from _walk(schema["items"], depth + 1)


def test_case_count():
    # 11 tools per model x 34 models + 6 model-independent tools
    assert len(_G.models()) == 34
    assert len(CASES) == 11 * 34 + 6


@pytest.mark.parametrize("tool,model", CASES)
def test_generated_schema(tool, model):
    d = _describe(tool, model)
    try:
        gen = build_tool(d)
    except ValueError as exc:
        # only a tool with nothing but destructive actions may refuse
        assert all(a["kind"] == "destructive" for a in d["actions"]), exc
        return
    schema = gen.input_schema
    text = json.dumps(schema)
    for key in BANNED:
        assert f'"{key}"' not in text
    assert max(depth for _, depth in _walk(schema)) <= 2
    assert schema["required"][0] == "board"
    assert schema["additionalProperties"] is False

    options = {o["name"]: o for o in d["options"]}
    actions = {a["name"]: a for a in d["actions"]}
    if "action" in schema["properties"]:
        enum = schema["properties"]["action"]["enum"]
        assert all(actions[a]["kind"] != "destructive" for a in enum)
        assert set(enum) == {a for a, x in actions.items() if x["kind"] != "destructive"}
        assert schema["properties"]["action"]["default"] in enum

    for prop, p in gen.params.items():
        s = schema["properties"][prop]
        item = s["items"] if s.get("type") == "array" else s
        if p.source == "option":
            o = options[p.name]
            assert o["kind"] != "destructive" and not o["standard"] and o["name"] not in ("out", "force")
            if not o["infinite"]:
                if o["minimum"] is not None:
                    assert item["minimum"] == o["minimum"]
                if o["maximum"] is not None:
                    assert item["maximum"] == o["maximum"]
            if o["type"] == "enum":
                assert item["enum"] == o["enum"]
        if "default" in s:
            assert validate(s["default"], {k: v for k, v in s.items() if k != "description"}) == []

    # every kept action gives a command line that starts with its form
    for a in gen.actions:
        act, argv = gen.argv({"board": "b", "action": a["name"]})
        assert act == a["name"] and argv[0] in a["forms"]

    # the output schema takes what the mock (the declared result fields) gives
    out_schema = gen.output_schema
    for a in (gen.actions or [None]):
        name = a["name"] if a else None
        env = {"schema": "rp-cli/1", "tool": tool, "ok": True, "result": synth_result(d, name),
               "warnings": [], "elapsed_s": 0.0}
        assert validate(env, out_schema) == [], (name, validate(env, out_schema))


@pytest.mark.parametrize("tool", ["calib", "monitor", "profiles", "lease"])
def test_destructive_only_with_flag(tool):
    d = _G.describe(tool, golden_mod.BASELINE_MODEL)
    destr = {a["name"] for a in d["actions"] if a["kind"] == "destructive"}
    assert destr, tool
    try:
        safe = build_tool(d)
        assert not destr & set(safe.input_schema["properties"].get("action", {}).get("enum", []))
    except ValueError:
        pass
    full = build_tool(d, allow_destructive=True)
    enum = set(full.input_schema["properties"].get("action", {}).get("enum", [full.default_action]))
    assert destr <= enum
    assert full.annotations["destructiveHint"] is True


def test_calib_yes_option_hidden():
    d = _G.describe("calib", golden_mod.BASELINE_MODEL)
    assert "yes" not in build_tool(d).input_schema["properties"]
    assert "yes" in build_tool(d, allow_destructive=True).input_schema["properties"]


def test_generate_argv():
    gen = build_tool(_G.describe("rp-generate", "STEM_125_14_v1_1"), "rp_gen_set", actions=["set"])
    assert "action" not in gen.input_schema["properties"]
    act, argv = gen.argv({"board": "rp30", "channel": "1", "freq": 1000.0, "amplitude": 0.5,
                          "wave": "square", "calibration": False})
    assert act == "set"
    assert argv == ["--set", "--channel=1", "--freq=1000", "--amplitude=0.5", "--wave=square", "--calibration=false"]


def test_generate_ranges_follow_the_model():
    f125 = build_tool(_G.describe("rp-generate", "STEM_125_14_v1_1")).input_schema["properties"]["freq"]
    f250 = build_tool(_G.describe("rp-generate", "STEM_250_12_v1_1")).input_schema["properties"]["freq"]
    assert f125["maximum"] != f250["maximum"]


def test_args_and_repeatable_and_flags():
    gen = build_tool(_G.describe("dio", "STEM_125_14_v1_1"))
    act, argv = gen.argv({"board": "b", "action": "set", "set_pin": ["DIO0_P=1", "LED0=0"]})
    assert argv == ["--set", "DIO0_P=1", "LED0=0"]
    with pytest.raises(ArgumentError):
        gen.argv({"board": "b", "action": "get", "set_pin": ["DIO0_P=1"]})
    la = build_tool(_G.describe("rp-la", "STEM_125_14_v1_1"))
    assert la.input_schema["properties"]["trigger"]["type"] == "array"
    _, argv = la.argv({"board": "b", "trigger": ["DIN0=rising", "DIN1=high"]})
    assert argv[-2:] == ["--trigger=DIN0=rising", "--trigger=DIN1=high"]


def test_infinite_duration():
    gen = build_tool(_G.describe("rp-acquire", "STEM_125_14_v1_1"))
    s = gen.input_schema["properties"]["timeout"]
    assert s["type"] == "number" and "no limit" in s["description"]
    _, argv = gen.argv({"board": "b", "timeout": -1})
    assert "--timeout=inf" in argv


def test_option_of_another_action_is_refused():
    gen = build_tool(_G.describe("rp-generate", "STEM_125_14_v1_1"))
    only = [p for p in gen.params.values() if p.actions and "stop" not in p.actions]
    assert only
    with pytest.raises(ArgumentError):
        gen.argv({"board": "b", "action": "stop", only[0].prop: True if only[0].type in ("flag", "bool") else 1})


def test_variadic_positional():
    gen = build_tool(_G.describe("monitor", "STEM_125_14_v1_1"), actions=["sdac"])
    _, argv = gen.argv({"board": "b", "voltage": [0.5, 1.0]})
    assert argv == ["--sdac", "0.5", "1"]
