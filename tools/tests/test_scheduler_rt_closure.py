import importlib.util
from pathlib import Path
import unittest
spec = importlib.util.spec_from_file_location("closure", Path(__file__).resolve().parents[1] / "check_scheduler_rt_closure.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


class Closure(unittest.TestCase):
    def setUp(self):
        self.elf = module.symbols("""40380000 g F .iram0.text 00000010 root
40380010 l F .iram0.text 00000004 helper
42000000 g F .flash.text 00000004 unsafe""")
        self.rom = module.symbols("40000354 g F .text 00000004 memset")

    def run_audit(self, text):
        return module.audit(self.elf, self.rom, module.instructions(text), ["root"])

    def test_direct(self):
        result = self.run_audit("40380000: 2801 jal 40380010 <helper>\n40380010: 8082 ret")
        self.assertTrue(result["direct_code_placement_pass"])
        self.assertEqual(result["elf_functions_reached"], 2)

    def test_flash(self):
        result = self.run_audit("40380000: 2801 jal 42000000 <unsafe>")
        self.assertFalse(result["direct_code_placement_pass"])

    def test_rom_and_indirect(self):
        result = self.run_audit("40380000: 000080e7 jalr 0(ra) # 40000354 <memset>\n40380004: 9782 jalr a5")
        self.assertTrue(result["direct_code_placement_pass"])
        self.assertFalse(result["fully_closed"])
        self.assertEqual(len(result["rom_targets"]), 1)
        self.assertEqual(len(result["indirect_calls"]), 1)

    def test_absolute_rom_alias(self):
        self.elf += module.symbols("40000354 g F *ABS* 00000000 memset")
        result = self.run_audit("40380000: 000080e7 jalr 0(ra) # 40000354 <memset>")
        self.assertTrue(result["direct_code_placement_pass"])
        self.assertEqual(len(result["rom_targets"]), 1)
        self.rom = []
        self.assertFalse(self.run_audit("40380000: 2801 jal 40000354 <memset>")["direct_code_placement_pass"])

    def test_rom_notype_requires_instruction(self):
        table = "40000354 g .fixed.text 00000000 __call_memset"
        self.rom = module.rom_code_symbols(table, [])
        self.assertFalse(self.run_audit("40380000: 2801 jal 40000354 <memset>")["direct_code_placement_pass"])
        self.rom = module.rom_code_symbols(table, module.instructions("40000354: a001 j 40001000 <body>"))
        self.assertTrue(self.run_audit("40380000: 2801 jal 40000354 <memset>")["direct_code_placement_pass"])

    def test_unknown(self):
        result = self.run_audit("40380000: a001 j 50000000 <unmapped>")
        self.assertFalse(result["direct_code_placement_pass"])

    def test_section_order(self):
        result = self.run_audit("42000000: 8082 ret\n40380000: 2801 jal 42000000 <unsafe>")
        self.assertFalse(result["direct_code_placement_pass"])

    def test_empty_body(self):
        result = self.run_audit("")
        self.assertFalse(result["direct_code_placement_pass"])

    def test_missing(self):
        result = module.audit([], [], [], ["missing"])
        self.assertFalse(result["direct_code_placement_pass"])


if __name__ == "__main__":
    unittest.main()
