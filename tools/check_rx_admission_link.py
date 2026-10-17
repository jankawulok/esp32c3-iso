#!/usr/bin/env python3
"""Check opt-in admission relocation and exact caller instruction fingerprint in a linked C3 ELF. Run with IDF Python."""
import argparse
import struct
from elftools.elf.elffile import ELFFile

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('elf')
a=p.parse_args()
with open(a.elf,'rb') as f:
    elf=ELFFile(f)
    assert elf.elfclass==32 and elf.little_endian and elf['e_machine']=='EM_RISCV','expected C3 RISC-V ELF32 LE'
    table=elf.get_section_by_name('.symtab')
    assert table is not None,'missing symbol table'
    def symbol(name):
        found=table.get_symbol_by_name(name)
        assert found and len(found)==1,f'missing/ambiguous {name}'
        return found[0]
    ro=symbol('r_ip_funcs_ro')
    wrapper=symbol('__wrap_r_llm_no_activity')
    stock=symbol('r_llm_no_activity')
    section=elf.get_section(ro['st_shndx'])
    offset=ro['st_value']-section['sh_addr']+0x50c
    assert 0<=offset and offset+4<=section['sh_size'],'table slot out of bounds'
    target=struct.unpack_from('<I',section.data(),offset)[0]
    assert target==wrapper['st_value'],f'module slot points to {target:#x}, not wrapper'
    assert target!=stock['st_value'],'wrapper aliases stock'
    handler=symbol('f_hci_le_enh_rx_test_cmd_handler')
    text=elf.get_section(handler['st_shndx'])
    start=handler['st_value']-text['sh_addr']+0x10
    assert text.data()[start:start+14]==bytes.fromhex('83 a7 c7 50 06 ce ae 84 2a 84 82 97 b1 45'),'handler fingerprint changed'
    print(f'RX admission relocation: PASS slot+0x50c={target:#x}, stock={stock["st_value"]:#x} (link evidence only)')
