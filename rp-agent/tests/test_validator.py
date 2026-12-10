from __future__ import annotations

import pytest

from rp_agent.mcp.schema import SchemaError, validate

S = {
    "type": "object",
    "properties": {
        "board": {"type": "string"},
        "freq": {"type": "number", "minimum": 0, "maximum": 1e6},
        "count": {"type": "integer", "minimum": 1},
        "wave": {"type": "string", "enum": ["sine", "square"]},
        "on": {"type": "boolean"},
        "pins": {"type": "array", "items": {"type": "string", "enum": ["A", "B"]}, "minItems": 1},
        "maybe": {"type": ["number", "null"]},
    },
    "required": ["board"],
    "additionalProperties": False,
}


def test_valid():
    assert validate({"board": "rp30", "freq": 1000, "count": 2, "wave": "sine", "on": True,
                     "pins": ["A"], "maybe": None}, S) == []


@pytest.mark.parametrize("args, fragment", [
    ({}, "board: is required"),
    ({"board": 1}, "board: expected string"),
    ({"board": "x", "freq": -1}, "below the minimum"),
    ({"board": "x", "freq": 2e6}, "above the maximum"),
    ({"board": "x", "freq": "1k"}, "freq: expected number"),
    ({"board": "x", "freq": float("nan")}, "expected number"),
    ({"board": "x", "count": 1.5}, "expected integer"),
    ({"board": "x", "count": True}, "expected integer"),
    ({"board": "x", "on": 1}, "expected boolean"),
    ({"board": "x", "wave": "saw"}, "is not one of"),
    ({"board": "x", "pins": []}, "at least 1"),
    ({"board": "x", "pins": ["C"]}, "pins[0]"),
    ({"board": "x", "other": 1}, "other: unknown property"),
])
def test_invalid(args, fragment):
    errs = validate(args, S)
    assert errs and any(fragment in e for e in errs), errs


def test_integer_float_with_integer_value():
    assert validate(3.0, {"type": "integer"}) == []


def test_unsupported_keywords():
    with pytest.raises(SchemaError):
        validate(1, {"oneOf": [{"type": "integer"}]})
