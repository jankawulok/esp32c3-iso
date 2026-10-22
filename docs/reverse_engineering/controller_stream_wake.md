# C3 native scheduler semaphore wake

Pinned archive: ESP-IDF fff9895c82d744c7237be8847347bdd1b07c6643 dirty SDK,
C3 controller51d9dfd. Active link map selects `libbtdm_app.a`; the flash-only
archive was compared separately. Their objects differ: do not substitute one
archive's direct-call offsets for the active table-dispatch build. This is a recovered machine interface,
not an ESP-IDF public API. No new native layout is declared.

## Evidence and bounds

CONFIRMED by RISC-V objdump with relocations (`task.o`, `arch_main.o`, `intc.o`):

- `r_btdm_task_post_hack` offsets0..0x1e accepts event in a0, pointer in a1,
  length in a2, wait selector in a3. It rejects event>13; otherwise rearranges
  a3->a4, a2->a3, a1->a2, zero->a1 and tail-dispatches platform+260. `plf_funcs.o` relocation0x104
  identifies `r_btdm_task_post_impl` (flash-only build calls it directly). Return a0 is native status. Native call sites such as
  `btdm_controller_disable` pass10,NULL,0,1; these are lifecycle events, NOT
  suitable generic wake IDs.
- `r_btdm_task_post_impl`0..0x1c tests `(0x2f84 >> event)&1`. For event0 this
  branches to0xd2, sets return status0 and jumps to0xa6. It bypasses both
  payload allocator at OSI+116 and queue send at OSI+84. At0xa6..0xbc it gives
  the existing native semaphore (OSI+56), read at+8 from the result of platform
  +248. `plf_funcs.o` relocation0xf8 identifies `r_btdm_vnd_ol_task_env_get`.
  The SDK OSI table maps+56 to its semaphore-give wrapper. Our component never
  declares that local object's layout or writes it directly.
- `r_rwbtdm_isr_wrapper_hack` in `intc.o` first calls `r_rwble_isr_hack`, then
  tailcalls `r_btdm_task_post_from_isr_hack` with event0. Its implementation
  likewise skips payload queueing for event0 and gives the native semaphore.
- `btdm_controller_task` waits on that semaphore at0x44..0x56. After wake it drains
  the existing native queue at0x12a..0x142. With no queued message and no prior
  dispatch,0x146..0x150 calls `btdm_rw_run` using its existing lifecycle state.
  That function calls `rw_schedule` at0x7c when the controller is enabled. The
  existing wrapper around relocated `r_rwip_schedule` then checks current ACL
  timing before any experimental publication.

Thus the narrow normal-task call is four zero register arguments, returning0,
with no HCI command, payload allocation, queue insertion or offload registration.
Semaphore gives may coalesce: a counted post is NOT a proven distinct wake or
successful admission. Other event IDs have different effects; event2 dispatches
HCI processing,7/8/9/10 control lifecycle or RF initialization. Do not substitute
those IDs or use signal1, which may belong to coexistence.

## Implementation boundary

The experimental stream owner calls this only after its constructor lease is
held and a new radio request can be prepared. The original controller task still
performs native scheduling and concrete ACL/epoch/backing validation. Normal
native dispatch is forwarded exactly once. The component makes no direct
semaphore/table accesses and performs no RF/PHY changes for waking. No controller
callback or ISR allocates or logs. The feature defaults OFF.

Tool limit: REA MCP tools are absent in this session. Read-only REA6.7.0 doctor
reported missing client registration/Ghidra environment, with Hopper present.
No setup/configuration/engine installation was performed. The conclusions above
are from the already available pinned RISC-V archive disassembler and SDK OSI
source; they do not claim Ghidra decompilation or runtime safety by themselves.
Live tests and remaining cadence limits are recorded in `../validation.md`.


Active object SHA256 (`libbtdm_app.a`):
- task.o:9e7fbce429403e6a7c28d9a3beed1a35029d285981243ef754906ecf5b7d54ac
- arch_main.o:ae7c45fe92a3914a5478e64a15fbe38670e7e28ede9d6fc37157edb5661a1fb6
- intc.o:2c501f255a33f647f66f3bc1f741fc37ee52ae6b445762ae97f42cb8753f4f35

Active ISR wrapper dispatches platform+136, then event0 through platform+44;
relocation0x2c identifies the native ISR task-post entry. The active stream's
`r_btdm_task_post_hack` linked at42045d96 in the inspected map. Addresses are
build-specific, not hard-coded into the component.
