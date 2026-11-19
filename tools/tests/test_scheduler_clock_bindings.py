import importlib.util
from pathlib import Path
import struct
import unittest
spec = importlib.util.spec_from_file_location("clock_bindings", Path(__file__).resolve().parents[1] / "check_scheduler_clock_bindings.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


class Clock(unittest.TestCase):
    def setUp(self):
        self.symbols = """3c000000 l O .flash.rodata 000000fc osi_funcs_ro
400014b4 g F *ABS* 00000052 r_rwip_time_get
40380000 l F .iram0.text 0000001a global_interrupt_disable
40380020 l F .iram0.text 0000001a global_interrupt_restore"""
        raw = bytearray(28)
        struct.pack_into("<II", raw, 0, 0xFADEBEAD, 0x1000B)
        struct.pack_into("<II", raw, 20, 0x40380000, 0x40380020)
        self.memory = {0x3C000000 + i: value for i, value in enumerate(raw)}

    def test_manifest(self):
        self.assertEqual(module.manifest(self.symbols, self.memory)["expected_routes"]["disable"], 0x40380000)

    def test_mismatch(self):
        self.memory[0x3C000014] ^= 1
        with self.assertRaises(ValueError):
            module.manifest(self.symbols, self.memory)

    def test_flash_missing_ambiguous(self):
        with self.assertRaises(ValueError):
            module.manifest(self.symbols.replace(".iram0.text", ".flash.text"), self.memory)
        with self.assertRaises(ValueError):
            module.manifest(self.symbols + "\n" + self.symbols.splitlines()[0], self.memory)
        self.memory.pop(0x3C000000)
        with self.assertRaises(ValueError):
            module.manifest(self.symbols, self.memory)

    def test_dump(self):
        self.assertEqual(module.section_bytes(" 3c000000 adbe defa\n"), {})
        data = module.section_bytes(" 3c000000 adbe defa unrelated\n 3c000000 adbeedfa 0b000100  ........")
        self.assertEqual(bytes(data[0x3C000000 + i] for i in range(4)), bytes.fromhex("adbeedfa"))
        self.assertEqual(len(module.section_bytes(" 3c000000 adbeedfa 0b000100 00000000     deadbeef")), 12)


if __name__ == "__main__":
    unittest.main()
