#!/usr/bin/env python3
"""Check pinned official IEEE 802.15.4 declarations and component definitions.
Source-level compatibility check only; builds verify types and tests verify behavior.
"""
import argparse
import json
import os
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
HEADER = Path("components/ieee802154/include/esp_ieee802154.h")


def strip_comments(text):
    return re.sub(r"/\*.*?\*/|//[^\n]*", "", text, flags=re.S)


def functions(text, terminator, skip_optional=False):
    """Extract esp_ieee802154_* declarations or definitions."""
    text = strip_comments(text)
    if skip_optional:
        # Remove optional debug-only Kconfig blocks that are disabled on C3.
        for macro in ("CONFIG_IEEE802154_TXRX_STATISTIC",
                      "CONFIG_IEEE802154_RX_BUFFER_STATISTIC",
                      "CONFIG_IEEE802154_RECORD"):
            text = re.sub(rf"#if\s+{macro}\b.*?#endif[^\n]*", "", text, flags=re.S)
    found = []
    pat = re.compile(
        r"\b(?:extern\s+)?(?:__attribute__\s*\(\([^)]*\)\)\s*)?"
        r"(?:const\s+)?(?:[A-Za-z_]\w*(?:\s*\*)*)\s+(esp_ieee802154_\w+)\s*\(",
        re.S,
    )
    for match in pat.finditer(text):
        end, depth = match.end(), 1
        while end < len(text) and depth:
            depth += (text[end] == "(") - (text[end] == ")")
            end += 1
        if depth:
            raise ValueError("unclosed declaration: " + match.group(1))
        tail = text[end:].lstrip()
        if tail.startswith(terminator):
            raw = match.group(0)[:-1]
            # Normalize whitespace and strip leading extern / attribute for comparison.
            prefix_end = match.end()
            sig_text = text[match.start():prefix_end]
            sig_text = re.sub(r"\bextern\s+", "", sig_text)
            sig_text = re.sub(r"__attribute__\s*\(\([^)]*\)\)\s*", "", sig_text)
            # Re-parse up to matching ')'
            s = text[match.start():end]
            s = re.sub(r"\bextern\s+", "", s)
            s = re.sub(r"__attribute__\s*\(\([^)]*\)\)\s*", "", s)
            signature = " ".join(re.findall(r"\w+|[^\s\w]", s))
            found.append((match.group(1), signature))
    return found


def check(idf, component, manifest):
    expected = json.loads(manifest.read_text())
    declared = functions((idf / HEADER).read_text(), ";", skip_optional=True)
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
            errors.append(
                f"official declaration changed: {name}\n"
                f"  expected: {expected[name]['declaration']}\n"
                f"  actual:   {actual[name]}"
            )

    definitions = {}
    for source in sorted(component.glob("c3_i154_*.c")):
        for name, _ in functions(source.read_text(), "{", skip_optional=False):
            definitions.setdefault(name, []).append(source.name)

    for name, entry in expected.items():
        sources = definitions.get(name, [])
        if len(sources) != 1:
            errors.append(f"{name}: expected one definition, found {len(sources)} ({sources})")
            continue
        status = entry["status"]
        if status == "functional":
            if sources[0] != "c3_i154_api.c":
                errors.append(f"functional API {name} must be in c3_i154_api.c (got {sources[0]})")
        elif status == "unsupported":
            if sources[0] != "c3_i154_unsupported.c":
                errors.append(f"unsupported API {name} must be in c3_i154_unsupported.c (got {sources[0]})")
        else:
            errors.append("invalid classification: " + name)

    for name in sorted(set(definitions) - set(expected)):
        errors.append("unclassified component IEEE 802.15.4 function: " + name)

    functional_count = sum(e["status"] == "functional" for e in expected.values())
    unsupported_count = sum(e["status"] == "unsupported" for e in expected.values())
    return errors, functional_count, unsupported_count, len(expected)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--idf", type=Path, default=os.environ.get("IDF_PATH"))
    parser.add_argument("--component", type=Path, default=ROOT / "components/c3_cis_re")
    parser.add_argument("--manifest", type=Path, default=ROOT / "tools/ieee802154_api_coverage.json")
    parser.add_argument("--write-manifest", action="store_true",
                        help="Generate manifest skeleton from pinned IDF header")
    args = parser.parse_args()
    if args.idf is None:
        parser.error("set IDF_PATH or pass --idf for the pinned SDK")
    if args.write_manifest:
        declared = functions((args.idf / HEADER).read_text(), ";", skip_optional=True)
        existing = json.loads(args.manifest.read_text()) if args.manifest.is_file() else {}
        out = {}
        for name, sig in sorted(declared):
            out[name] = {
                "status": existing.get(name, {}).get("status", "functional"),
                "declaration": sig,
            }
        args.manifest.write_text(json.dumps(out, indent=2) + "\n")
        print(f"Wrote {len(out)} declarations to {args.manifest}")
        return 0
    try:
        errors, functional, unsupported, total = check(args.idf, args.component, args.manifest)
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f"IEEE 802.15.4 API check failed: {error}\n")
    for error in errors:
        print("ERROR: " + error, file=sys.stderr)
    if errors:
        return 1
    print(f"IEEE 802.15.4 API coverage: PASS ({functional} functional, {unsupported} unsupported, {total} total definitions; source check only)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
