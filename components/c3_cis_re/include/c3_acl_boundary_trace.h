#pragma once
#include <stdint.h>
/* Component-owned observations, not native ABI structures. */
void c3_acl_boundary_record(uint32_t kind,uintptr_t a,uintptr_t b,uintptr_t c);
void c3_acl_boundary_bis(uint32_t kind,uintptr_t object);
void c3_acl_boundary_drain(void);
