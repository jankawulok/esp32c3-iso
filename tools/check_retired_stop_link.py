#!/usr/bin/env python3
"""Verify pinned stop caller/helper evidence in a linked C3 research ELF.

The runtime IP+540 installation is checked by the component and its completed
stop receipt. This tool checks link evidence only, not radio ownership.
"""
import argparse
import struct
from elftools.elf.elffile import ELFFile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('elf')
args = parser.parse_args()
with open(args.elf, 'rb') as stream:
    elf = ELFFile(stream)
    assert elf.elfclass == 32 and elf.little_endian and elf['e_machine'] == 'EM_RISCV'
    symbols = elf.get_section_by_name('.symtab')
    assert symbols is not None, 'missing symbols'

    def symbol(name):
        found = symbols.get_symbol_by_name(name)
        assert found and len(found) == 1, f'missing/ambiguous {name}'
        return found[0]

    def data(name, offset, length):
        item = symbol(name)
        assert isinstance(item['st_shndx'], int), f'{name} has no bytes'
        section = elf.get_section(item['st_shndx'])
        start = item['st_value'] - section['sh_addr'] + offset
        assert 0 <= start and start + length <= section['sh_size']
        return section.data()[start:start + length]

    for offset, target in [(200, 'r_ke_msg_alloc'), (224, 'r_ke_msg_send'),
                           (488, 'r_rf_force_agc_enable')]:
        value = struct.unpack('<I', data('r_modules_funcs_ro', offset, 4))[0]
        assert value == symbol(target)['st_value'], f'changed module+{offset}'
    assert data('f_hci_le_test_end_cmd_handler', 0x10, 6) == bytes.fromhex(
        '83 a7 c7 21 82 97'), 'changed TestEnd IP+540 call'
    assert symbol('replacement_retired_stop')['st_size'] > 0, 'replacement not compiled'
    assert data('r_lld_test_stop_hack', 0x74, 4) == bytes.fromhex(
        '23 20 04 00'), 'changed native inactive control-clear evidence'
    print('Retired RX stop: PASS (caller IP+540, helper slots, replacement present; link evidence only)')
