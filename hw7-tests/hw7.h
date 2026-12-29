// Shared definitions for homework 7 (sleep/wakeup, semaphores, barriers).
// This header is included by the kernel and by the user-level tests.  It
// pulls in homework 6's ABI (and, through hw6.h, homework 5's), because
// homework 7 continues on top of the homework 6 kernel.

#ifndef __HW7_H__
#define __HW7_H__

#include "hw6.h"

// Table sizes.  Both tables are fixed-size arrays in the kernel.
#define NSEM 32 // maximum number of semaphores
#define NBAR 16 // maximum number of barriers

// semctl() commands.
#define SEM_RMID 0 // remove a semaphore, waking blocked waiters with -1
#define SEM_STAT 1 // copy a struct seminfo to the user pointer

// Returned by semctl(SEM_STAT, ...) and barstat().
struct seminfo {
  int value;  // tokens available (including one reserved for a woken waiter)
  int nwait;  // processes currently blocked in semwait()
  int npost;  // total successful sempost() calls
  int nwaits; // total semwait() calls that had to block
};

struct barinfo {
  int n;        // parties per round, as given to baralloc()
  int arrivals; // processes that have arrived in the current round
  int nwait;    // processes currently blocked in barwait()
  int gen;      // completed (or broken) rounds so far
};

#endif
