#!/usr/bin/env python3
"""Check pinned official ISO declarations, definitions and documented coverage.
Source-level compatibility check only; builds verify types and tests verify behavior.
"""
import argparse
import json
import os
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
HEADER = Path("components/bt/esp_ble_iso/api/include/esp_ble_iso_common_api.h")


def functions(text, terminator):
    """Extract esp_err_t API declarations/definitions, including callback args."""
    text = re.sub(r"/\*.*?\*/|//[^\n]*", "", text, flags=re.S)
    found = []
    for match in re.finditer(r"\besp_err_t\s+(esp_ble_iso_\w+)\s*\(", text):
        end, depth = match.end(), 1
        while end < len(text) and depth:
            depth += (text[end] == "(") - (text[end] == ")")
            end += 1
        if depth:
            raise ValueError("unclosed declaration: " + match[1])
        if text[end:].lstrip().startswith(terminator):
            signature = " ".join(re.findall(r"\w+|[^\s\w]", text[match.start():end]))
            found.append((match[1], signature))
    return found


def check(idf, component, readme, manifest):
    expected = json.loads(manifest.read_text())
    declared = functions((idf / HEADER).read_text(), ";")
    errors = []
    names = [name for name, _ in declared]
    if len(names) != len(set(names)):
        errors.append("duplicate official declaration")
    actual = dict(declared)
    for name in sorted(set(actual) | set(expected)):
        if name not in expected:
            errors.append("new official function requires classification: " + name)
        elif name not in actual:
            errors.append("official function removed: " + name)
        elif actual[name] != expected[name]["declaration"]:
            errors.append("official declaration changed: " + name)
    definitions = {}
    for source in sorted(component.glob("*.c")):
        for name, _ in functions(source.read_text(), "{"):
            definitions.setdefault(name, []).append(source.name)
    for name, entry in expected.items():
        sources = definitions.get(name, [])
        if len(sources) != 1:
            errors.append(f"{name}: expected one definition, found {len(sources)} ({sources})")
        elif (sources[0] == "c3_native_iso_unsupported.c") != (entry["status"] == "unsupported"):
            errors.append("definition/classification mismatch: " + name)
        if entry["status"] not in ("functional", "unsupported"):
            errors.append("invalid classification: " + name)
    for name in sorted(set(definitions) - set(expected)):
        errors.append("unclassified component ISO function: " + name)
    doc = readme.read_text()
    sections = doc.split("### Functional receiver subset", 1)
    if len(sections) != 2 or "### Defined but unsupported" not in sections[1]:
        errors.append("README coverage sections missing")
    else:
        functional, unsupported = sections[1].split("### Defined but unsupported", 1)
        unsupported = unsupported.split("### Optional component diagnostics", 1)[0]
        for name, entry in expected.items():
            section = functional if entry["status"] == "functional" else unsupported
            if "`" + name + "`" not in section:
                errors.append("README classification missing: " + name)
    count = sum(e["status"] == "functional" for e in expected.values())
    if f"{count} of {len(expected)} functions" not in doc:
        errors.append("README function count is stale")
    return errors, count, len(expected)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--idf", type=Path, default=os.environ.get("IDF_PATH"))
    parser.add_argument("--component", type=Path, default=ROOT / "components/c3_cis_re")
    parser.add_argument("--readme", type=Path, default=ROOT / "README.md")
    parser.add_argument("--manifest", type=Path, default=ROOT / "tools/iso_api_coverage.json")
    args = parser.parse_args()
    if args.idf is None:
        parser.error("set IDF_PATH or pass --idf for the pinned SDK")
    try:
        errors, supported, total = check(args.idf, args.component, args.readme, args.manifest)
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f"ISO API check failed: {error}\n")
    for error in errors:
        print("ERROR: " + error, file=sys.stderr)
    if errors:
        return 1
    print(f"ISO API coverage: PASS ({supported}/{total} functional, {total} definitions; source check only)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
