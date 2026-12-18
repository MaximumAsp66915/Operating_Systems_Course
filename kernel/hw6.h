// Shared definitions for homework 6 (copy-on-write fork + demand paging).
// The kernel and the user-level tests both include this header.  It also
// pulls in homework 5's ABI (struct pgtbl_ent, PTE_SHM, NSHM, ...), because
// homework 6 continues on top of the homework 5 kernel.

#ifndef __HW6_H__
#define __HW6_H__

#include "hw5.h"

// The kernel defines PGSIZE in riscv.h; user programs only see this header.
#ifndef PGSIZE
#define PGSIZE 4096
#endif

// Sv39 PTE flag bits.  The kernel also gets these from riscv.h; the guard
// keeps the two definitions harmless when both headers are included.
#ifndef PTE_V
#define PTE_V (1L << 0)
#define PTE_R (1L << 1)
#define PTE_W (1L << 2)
#define PTE_X (1L << 3)
#define PTE_U (1L << 4)
#endif

// Software PTE bit (Sv39 RSW bit 9) that marks a copy-on-write page.
// Bit 8 is already used by PTE_SHM from homework 5.
#define PTE_COW (1L << 9)

#endif
