#!/usr/bin/env python3
"""Validates JSON documents against a schema of rp-cli (envelope.schema.json, describe.schema.json).

  validate.py SCHEMA [FILE ...]

Every non-empty line of the files (or of stdin, without files or with "-") is one JSON document,
as the tools print them. Prints one line per invalid document.

Exit codes: 0 all valid, 1 a document is invalid or not JSON, 2 usage, 77 the Python package
jsonschema is missing (ctest treats 77 as skipped). jsonschema is in the board image and on the
boards; nothing is installed for this check.
"""
import json
import sys


def main():
    if len(sys.argv) < 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    try:
        import jsonschema
    except ImportError:
        print("validate.py: the Python package jsonschema is missing: skipped", file=sys.stderr)
        return 77
    with open(sys.argv[1], encoding="utf-8") as f:
        schema = json.load(f)
    validator_class = jsonschema.validators.validator_for(schema)
    validator_class.check_schema(schema)
    validator = validator_class(schema)

    sources = sys.argv[2:] or ["-"]
    documents = 0
    failures = 0
    for source in sources:
        stream = sys.stdin if source == "-" else open(source, encoding="utf-8")
        for number, line in enumerate(stream, 1):
            line = line.strip()
            if not line:
                continue
            documents += 1
            try:
                document = json.loads(line)
            except ValueError as e:
                failures += 1
                print(f"{source}:{number}: not JSON: {e}")
                continue
            for error in sorted(validator.iter_errors(document), key=lambda e: list(e.absolute_path)):
                failures += 1
                path = "/".join(str(p) for p in error.absolute_path) or "(root)"
                print(f"{source}:{number}: {path}: {error.message}")
        if stream is not sys.stdin:
            stream.close()
    if documents == 0:
        print("validate.py: no documents", file=sys.stderr)
        return 1
    print(f"validate.py: {documents} documents, {failures} problems", file=sys.stderr)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
