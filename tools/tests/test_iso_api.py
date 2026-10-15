#!/usr/bin/env python3
"""Positive/negative coverage-check fixtures; no SDK build or radio required."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

SCRIPT = Path(__file__).resolve().parents[1] / "check_iso_api.py"
spec = importlib.util.spec_from_file_location("iso_api", SCRIPT)
api = importlib.util.module_from_spec(spec)
spec.loader.exec_module(api)


class Coverage(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.component = self.root / "component"
        self.component.mkdir()
        self.header = self.root / api.HEADER
        self.header.parent.mkdir(parents=True)
        self.header.write_text("esp_err_t esp_ble_iso_a(int value);\n"
                               "esp_err_t esp_ble_iso_b(void);\n")
        self.supported = self.component / "relay.c"
        self.supported.write_text("esp_err_t esp_ble_iso_a(int value) {return 0;}\n")
        self.unsupported = self.component / "c3_native_iso_unsupported.c"
        self.unsupported.write_text("esp_err_t esp_ble_iso_b(void) {return 1;}\n")
        self.manifest = self.root / "manifest.json"
        self.manifest.write_text(json.dumps({name: {"declaration": signature,
            "status": "functional" if name.endswith("_a") else "unsupported"}
            for name, signature in api.functions(self.header.read_text(), ";")}))
        self.readme = self.root / "README.md"
        self.readme.write_text("1 of 2 functions\n### Functional receiver subset\n"
            "`esp_ble_iso_a`\n### Defined but unsupported\n`esp_ble_iso_b`\n"
            "### Optional component diagnostics\n")

    def errors(self):
        return api.check(self.root, self.component, self.readme, self.manifest)[0]

    def test_clean_and_whitespace(self):
        self.assertEqual(self.errors(), [])
        self.header.write_text("/* ignored */ esp_err_t\nesp_ble_iso_a( int value );\n"
                               "esp_err_t esp_ble_iso_b(void);\n")
        self.assertEqual(self.errors(), [])

    def test_missing_definition(self):
        self.supported.unlink()
        self.assertTrue(any("found 0" in e for e in self.errors()))

    def test_duplicate_definition(self):
        (self.component / "duplicate.c").write_text(self.supported.read_text())
        self.assertTrue(any("found 2" in e for e in self.errors()))

    def test_sdk_addition_removal_signature(self):
        original = self.header.read_text()
        for changed, message in [
            (original + "esp_err_t esp_ble_iso_new(void);", "new official function"),
            (original.replace("esp_err_t esp_ble_iso_b(void);", ""), "function removed"),
            (original.replace("int value", "uint32_t value"), "declaration changed")]:
            with self.subTest(message=message):
                self.header.write_text(changed)
                self.assertTrue(any(message in e for e in self.errors()))

    def test_documentation_and_classification(self):
        self.readme.write_text(self.readme.read_text().replace("1 of 2", "2 of 2")
            .replace("`esp_ble_iso_a`", "`missing`"))
        errors = self.errors()
        self.assertTrue(any("count is stale" in e for e in errors))
        self.assertTrue(any("classification missing" in e for e in errors))
        self.unsupported.rename(self.component / "new_backend.c")
        self.assertTrue(any("definition/classification mismatch" in e for e in self.errors()))

    def test_callback_parameter_and_comments(self):
        text = """/* esp_err_t esp_ble_iso_fake(void); */
        esp_err_t esp_ble_iso_parse(bool (*callback)(int, void *), void *context);
        // esp_err_t esp_ble_iso_other(void);
        """
        self.assertEqual([n for n, _ in api.functions(text, ";")], ["esp_ble_iso_parse"])


if __name__ == "__main__":
    unittest.main()
