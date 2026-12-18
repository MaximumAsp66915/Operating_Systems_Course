# Homework 6 tests — copy-on-write fork + demand paging

Run from the xv6 root directory (the directory that contains the Makefile):

```
python3 hw6-tests/grade-hw6.py
```

Homework 6 continues on top of the homework 5 kernel, so `kernel/hw5.h`,
`kernel/shm.c`, `mprotect()` and `freemem()` must already be present. The
script installs `kernel/hw6.h` and four test programs into the xv6 tree, adds
them to `UPROGS` if needed, builds xv6, boots it in QEMU with a single CPU,
and runs the four graded sections:

| Test | What it checks |
|---|---|
| `t_cowfork` | Copy-on-write fork: parent and child share one physical page before writing (verified with `pgtbl`), the writer gets a private page, the other side keeps its data, and read-only text pages stay read-only (a child writing address 0 must be killed) |
| `t_cowmem` | Physical-memory accounting: `fork` shares 64 touched pages instead of copying them, the child's writes allocate private pages, and everything returns to `freemem()` when the child exits |
| `t_lazy` | Demand paging: `sbrklazy` reserves address space without pages, the first read faults in a zero-filled page, untouched pages are not mapped, an address above `p->sz` still kills the process, and the child's pages are freed on exit |
| `t_regress` | Homework 5 features still work: `pgtbl`, `mprotect` (including breaking a COW page when it grants write access), and shared memory that stays shared across `fork` |

Output: `score: 4/4`. Exit code 0 = full score, 1 = some check failed,
2 = build/environment error.

Notes:

- QEMU boots with one CPU (`make qemu CPUS=1`) so page accounting and the
  fork tests are deterministic.
- The script installs `kernel/hw6.h` from this folder. This header is the
  shared ABI (it defines `PTE_COW` and the `PTE_*` bits used by the tests);
  do not modify it.
- `PTE_COW` is Sv39 RSW bit 9, because bit 8 is `PTE_SHM` from homework 5.
- If a test makes the kernel stop responding, the remaining sections are
  reported as "not run" instead of waiting for their timeouts.
