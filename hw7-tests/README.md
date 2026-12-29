# Homework 7 tests — semaphores, barriers, sleep/wakeup

Run from the xv6 root directory (the directory that contains the Makefile):

```
python3 hw7-tests/grade-hw7.py
```

Homework 7 continues on top of the homework 6 kernel, so `kernel/hw5.h`,
`kernel/hw6.h`, the copy-on-write fork and the homework 5 system calls must
already be present. The script installs `kernel/hw7.h` and six test programs
into the xv6 tree, adds them to `UPROGS` if needed, builds xv6, boots it in
QEMU with a single CPU, and runs the six graded sections:

| Test | What it checks |
|---|---|
| `t_sem` | `semget`/`semwait`/`sempost`/`semctl`: initial count, the fast path, post-before-wait, a waiter that really blocks, keys and `IPC_CREAT`/`IPC_EXCL`, argument checking |
| `t_mutex` | A semaphore used as a mutex: four children update one shared counter, the result must be exact and no two processes may be inside the critical section at once |
| `t_prodcons` | Bounded producer/consumer over homework 5 shared memory: producers really block on a full ring, and every item is consumed exactly once |
| `t_fair` | Strict FIFO handoff, a waiter killed before it can consume its token, `SEM_RMID` with a blocked waiter, and killing every waiter without losing tokens |
| `t_barrier` | A reusable barrier for four parties over five rounds (two rendezvous per round), plus the abandoned round when a party is killed and a fresh round afterwards |
| `t_regress` | Homework 5 and 6 still work: `pgtbl`, `mprotect`, copy-on-write fork, demand paging, shared memory, and `copyout` into a COW page from `semctl(SEM_STAT)` |

Output: `score: 6/6`. Exit code 0 = full score, 1 = some check failed,
2 = build/environment error.

Notes:

- QEMU boots with one CPU (`make qemu CPUS=1`) so the queue order in the
  FIFO test and the rendezvous order in the barrier test are deterministic.
- The script installs `kernel/hw7.h` from this folder; it is the shared ABI
  (table sizes, `SEM_*` commands, `struct seminfo`, `struct barinfo`). Do not
  modify it.
- If a test makes the kernel stop responding, the remaining sections are
  reported as "not run" instead of waiting for their timeouts.
