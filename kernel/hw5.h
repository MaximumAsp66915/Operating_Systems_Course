// Shared definitions for homework 5 (virtual memory).
// This header is included by the kernel and by the user-level tests.

#ifndef __HW5_H__
#define __HW5_H__

// The kernel defines PGSIZE in riscv.h; user programs do not see it.
#ifndef PGSIZE
#define PGSIZE 4096
#endif

// ---- mprotect protection bits -------------------------------------------
// Zero permissions (PROT_NONE) are not accepted by mprotect().
#define PROT_NONE  0x0
#define PROT_READ  0x1
#define PROT_WRITE 0x2
#define PROT_EXEC  0x4

// ---- SysV-style shared memory -------------------------------------------
#define IPC_PRIVATE 0
#define IPC_CREAT   01000
#define IPC_EXCL    02000
#define IPC_RMID    0

#define NSHM      16 // maximum number of shared segments
#define NSHMPAGES 64 // maximum number of pages per segment

// Software PTE bit (Sv39 RSW bit 8) that marks a shared-memory page.
// The segment owns such a page, not the process that maps it.
#define PTE_SHM (1L << 8)

// One leaf mapping returned by pgtbl().
struct pgtbl_ent {
  uint64 va;    // virtual address (page aligned)
  uint64 pa;    // physical address (page aligned)
  uint64 flags; // raw Sv39 PTE flags (PTE_V, PTE_R, ...)
};

#endif
