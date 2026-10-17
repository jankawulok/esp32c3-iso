#!/usr/bin/env python3
"""Check opt-in allocation guard relocation in a linked C3 ELF. Run with IDF Python."""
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
    wrapper=symbol('__wrap_r_llm_activity_free_get')
    stock=symbol('r_llm_activity_free_get')
    section=elf.get_section(ro['st_shndx'])
    offset=ro['st_value']-section['sh_addr']+0x4ac
    assert 0<=offset and offset+4<=section['sh_size'],'table slot out of bounds'
    target=struct.unpack_from('<I',section.data(),offset)[0]
    assert target==wrapper['st_value'],f'module slot points to {target:#x}, not wrapper'
    assert target!=stock['st_value'],'wrapper aliases stock'
    print(f'Activity allocation guard relocation: PASS slot+0x4ac={target:#x}, stock={stock["st_value"]:#x} (link evidence only)')
