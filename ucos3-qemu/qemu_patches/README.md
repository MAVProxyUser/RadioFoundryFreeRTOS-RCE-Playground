# QEMU accuracy fix: access-error fault on unassigned access

The dm32 QEMU board (`dm32uv-qemu-work/qemu`, a local clone of upstream) models addresses that no
region covers with a background `dm32.unassigned` region that returns `MEMTX_DECODE_ERROR`. But the
CSKY target had **no `do_transaction_failed` hook**, so that error was silently dropped: a wild
instruction fetch (e.g. a corrupted return address from a stack smash) did **not** fault, so the
firmware's fault vector was never reached and the crash-capture oracle never fired.

Real CK803 raises the **access-error exception (`EXCP_CSKY_DATA_ABORT`, vector 2)** on an access to an
unmapped address, vectored through VBR. This fix makes QEMU do the same.

## The change (my part of the committed diff `0001-dm32-access-fault-on-unassigned.patch`)
Three hunks in the CSKY target (the committed patch also carries the pre-existing local dm32/csky
work for those files; these are the lines this fix adds):

- `target/csky/helper.c` — implement the hook:
  ```c
  G_NORETURN void csky_cpu_do_transaction_failed(CPUState *cs, hwaddr physaddr,
          vaddr addr, unsigned size, MMUAccessType access_type,
          int mmu_idx, MemTxAttrs attrs, MemTxResult response, uintptr_t retaddr)
  {
      CPUCSKYState *env = cpu_env(cs);
      cpu_restore_state(cs, retaddr);
      if (access_type == MMU_INST_FETCH) {
          env->pc = addr;        /* EPC = the faulting fetch addr (e.g. corrupted r15) */
      }
      helper_exception(env, EXCP_CSKY_DATA_ABORT);   /* vec 2, vectored through VBR */
      g_assert_not_reached();
  }
  ```
- `target/csky/cpu.h` — declaration next to `csky_cpu_do_unaligned_access`.
- `target/csky/cpu.c` — wire it into `csky_tcg_ops`: `.do_transaction_failed = csky_cpu_do_transaction_failed,`

## Why it is accurate
`csky_cpu_tlb_fill` maps every page `PAGE_EXEC` (nommu), so a wild fetch reaches the MMIO unassigned
region's read, which returns `DECODE_ERROR`; `do_transaction_failed` is called (cputlb.c) with
`MMU_INST_FETCH`, and we raise the access-error exception with `EPC` = the faulting fetch address.
Data loads/stores to unmapped addresses now fault too (was silently returning 0 / dropping the error).

## Rebuild
```sh
cd dm32uv-qemu-work/qemu/build && ninja qemu-system-cskyv2
```

## Verified
A ramp overflow (record[i]=i) of `addAprsRecord` now vectors to the fault handler and the oracle prints
`vec=0x2 (access error)`, `EPC=` the ramp bytes at the saved-r15 offset (`0x5b5a5958` originally; now
`0x63626160` since the record-array fidelity model grew `addAprsRecord`'s frame → buffer→r15 = 96 in the
testbed, vs 116 on the stock). Committed in the qemu clone as `d91ec46`.
