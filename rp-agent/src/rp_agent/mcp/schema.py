"""A validator for the flat JSON Schemas of the tools (no jsonschema package).

Supported keywords: type (a name or a list), enum, const, minimum, maximum, required,
properties, additionalProperties (bool), items (one schema), minItems, maxItems. Nested
objects are checked the same way; $ref, oneOf, anyOf and the other combinators are not
supported (the generator never makes them) and raise SchemaError.
"""

from __future__ import annotations

import math
from typing import Any

UNSUPPORTED = ("$ref", "oneOf", "anyOf", "allOf", "not", "if", "then", "else",
               "dependentRequired", "dependentSchemas", "patternProperties")


class SchemaError(Exception):
    """The schema itself uses a keyword this validator does not know."""


def _type_ok(value: Any, name: str) -> bool:
    if name == "null":
        return value is None
    if name == "boolean":
        return isinstance(value, bool)
    if name == "integer":
        if isinstance(value, bool):
            return False
        if isinstance(value, int):
            return True
        return isinstance(value, float) and math.isfinite(value) and value.is_integer()
    if name == "number":
        return (isinstance(value, (int, float)) and not isinstance(value, bool)
                and (not isinstance(value, float) or math.isfinite(value)))
    if name == "string":
        return isinstance(value, str)
    if name == "array":
        return isinstance(value, list)
    if name == "object":
        return isinstance(value, dict)
    raise SchemaError(f"unknown type {name!r}")


def validate(value: Any, schema: dict, path: str = "") -> list[str]:
    """Return the list of problems (empty: valid). Each names the path, e.g. 'freq: ...'."""
    for key in UNSUPPORTED:
        if key in schema:
            raise SchemaError(f"{path or '<root>'}: keyword {key} is not supported")
    where = path or "arguments"
    errors: list[str] = []

    types = schema.get("type")
    if types is not None:
        names = [types] if isinstance(types, str) else list(types)
        if not any(_type_ok(value, t) for t in names):
            errors.append(f"{where}: expected {' or '.join(names)}, got {_kind(value)}")
            return errors

    if "const" in schema and value != schema["const"]:
        errors.append(f"{where}: must be {schema['const']!r}")
    if "enum" in schema and schema["enum"] is not None and value not in schema["enum"]:
        allowed = ", ".join(repr(v) for v in schema["enum"])
        errors.append(f"{where}: {value!r} is not one of {allowed}")

    if isinstance(value, (int, float)) and not isinstance(value, bool):
        lo, hi = schema.get("minimum"), schema.get("maximum")
        if lo is not None and value < lo:
            errors.append(f"{where}: {value} is below the minimum {lo}")
        if hi is not None and value > hi:
            errors.append(f"{where}: {value} is above the maximum {hi}")

    if isinstance(value, list):
        if "minItems" in schema and len(value) < schema["minItems"]:
            errors.append(f"{where}: needs at least {schema['minItems']} items")
        if "maxItems" in schema and len(value) > schema["maxItems"]:
            errors.append(f"{where}: takes at most {schema['maxItems']} items")
        items = schema.get("items")
        if isinstance(items, dict):
            for i, item in enumerate(value):
                errors.extend(validate(item, items, f"{path}[{i}]" if path else f"[{i}]"))

    if isinstance(value, dict):
        props = schema.get("properties", {})
        for name in schema.get("required", []):
            if name not in value:
                errors.append(f"{_join(path, name)}: is required")
        extra = schema.get("additionalProperties", True)
        for name, item in value.items():
            if name in props:
                errors.extend(validate(item, props[name], _join(path, name)))
            elif extra is False:
                errors.append(f"{_join(path, name)}: unknown property")
            elif isinstance(extra, dict):
                errors.extend(validate(item, extra, _join(path, name)))
    return errors


def _join(path: str, name: str) -> str:
    return f"{path}.{name}" if path else name


def _kind(value: Any) -> str:
    if value is None:
        return "null"
    if isinstance(value, bool):
        return "boolean"
    if isinstance(value, int):
        return "integer"
    if isinstance(value, float):
        return "number"
    if isinstance(value, str):
        return "string"
    if isinstance(value, list):
        return "array"
    if isinstance(value, dict):
        return "object"
    return type(value).__name__


def coerce(value: Any, schema: dict) -> Any:
    """Return a copy of value with numbers turned into strings where the schema wants only a
    string (models often send channel 1 for "1"). Integral floats lose the '.0'. Everything
    else is returned unchanged; validate() reports what is still wrong."""
    types = schema.get("type")
    names = [types] if isinstance(types, str) else list(types or [])
    if (names == ["string"] and isinstance(value, (int, float)) and not isinstance(value, bool)):
        if isinstance(value, float) and math.isfinite(value) and value.is_integer():
            return str(int(value))
        return str(value)
    if isinstance(value, list) and isinstance(schema.get("items"), dict):
        return [coerce(v, schema["items"]) for v in value]
    if isinstance(value, dict):
        props = schema.get("properties", {})
        return {k: coerce(v, props[k]) if k in props else v for k, v in value.items()}
    return value
