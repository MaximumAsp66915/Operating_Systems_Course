// t_meminfo: checks the freemem() and pgtbl() system calls.
//
// Verifies that freemem() reports the physical page free list, that
// pgtbl() walks the Sv39 page table and returns valid, aligned, unique
// leaf mappings, that the program text and the stack guard page have
// the expected protections, and that lazily allocated sbrk pages are
// absent until they are touched.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/hw5.h"
#include "user/user.h"

#define MAXENTS 512

static struct pgtbl_ent ents[MAXENTS];

static void
failed(const char *msg)
{
  printf("t_meminfo: FAILED: %s\n", msg);
  exit(1);
}

static int
count_range(uint64 lo, uint64 hi)
{
  int n = 0;
  int c = pgtbl(getpid(), ents, MAXENTS);

  if (c < 0)
    failed("pgtbl failed");
  for (int i = 0; i < c; i++)
    if (ents[i].va >= lo && ents[i].va < hi)
      n++;
  return n;
}

int
main(void)
{
  int n, i, j, found_text, found_guard;
  uint64 f0, f1, base;
  char *p;

  f0 = freemem();
  if (f0 == 0)
    failed("freemem returned 0");

  n = pgtbl(getpid(), ents, MAXENTS);
  if (n <= 0)
    failed("pgtbl returned no entries");

  // Every entry must describe a page-aligned valid leaf, and no
  // virtual address may appear twice.
  for (i = 0; i < n; i++) {
    if (ents[i].va % PGSIZE != 0)
      failed("pgtbl returned an unaligned virtual address");
    if (ents[i].pa % PGSIZE != 0)
      failed("pgtbl returned an unaligned physical address");
    if ((ents[i].flags & 1) == 0) // PTE_V
      failed("pgtbl returned an entry without PTE_V");
    if ((ents[i].flags & (2 | 4 | 8)) == 0) // R | W | X
      failed("pgtbl returned a non-leaf entry");
    for (j = 0; j < i; j++)
      if (ents[j].va == ents[i].va)
        failed("pgtbl returned a duplicate virtual address");
  }

  // Address 0 is the program text: readable and executable, user
  // accessible, and not writable.
  found_text = 0;
  for (i = 0; i < n; i++) {
    if (ents[i].va == 0) {
      found_text = 1;
      if ((ents[i].flags & 2) == 0) // PTE_R
        failed("the text page is not readable");
      if ((ents[i].flags & 8) == 0) // PTE_X
        failed("the text page is not executable");
      if (ents[i].flags & 4) // PTE_W
        failed("the text page is writable");
    }
  }
  if (!found_text)
    failed("pgtbl did not report the text page at address 0");

  // The stack guard page is a valid leaf without PTE_U at a low
  // address (the trampoline and trapframe live near MAXVA).
  found_guard = 0;
  for (i = 0; i < n; i++)
    if ((ents[i].flags & 16) == 0 && ents[i].va < 0x1000000000UL)
      found_guard = 1;
  if (!found_guard)
    failed("pgtbl did not report the stack guard page");

  // sbrklazy() reserves pages without mapping them.
  p = sbrklazy(4 * PGSIZE);
  if (p == SBRK_ERROR)
    failed("sbrklazy failed");
  base = (uint64)p;
  if (count_range(base, base + 4 * PGSIZE) != 0)
    failed("lazily allocated pages are mapped before being touched");

  f1 = freemem();
  p[0] = 1;
  p[PGSIZE] = 2;
  if (freemem() > f1 - 2)
    failed("touching two lazy pages did not consume physical memory");
  if (count_range(base, base + 2 * PGSIZE) != 2)
    failed("pgtbl does not show the pages after they are touched");

  // A buffer that is too small must be rejected.
  if (pgtbl(getpid(), ents, 1) != -1)
    failed("pgtbl must fail when the buffer is too small");

  // A pid that does not exist must be rejected.
  if (pgtbl(99999, ents, MAXENTS) != -1)
    failed("pgtbl must fail for a nonexistent pid");

  printf("t_meminfo: OK\n");
  exit(0);
}
