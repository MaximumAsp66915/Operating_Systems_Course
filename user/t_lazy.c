// t_lazy: demand paging for lazily reserved sbrk() memory.
//
// sbrklazy() reserves address space without allocating physical pages.
// A page is allocated (zero filled) only on first touch, untouched pages
// stay invisible in the page table, and an address above p->sz must still
// kill the process.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/hw6.h"
#include "user/user.h"

#define NRESERVE 100
#define MAXENTS  512

static struct pgtbl_ent ents[MAXENTS];

static void
failed(const char *msg)
{
  printf("t_lazy: FAILED: %s\n", msg);
  exit(1);
}

static int
mapped_in(uint64 base, uint64 len)
{
  int n = pgtbl(getpid(), ents, MAXENTS);
  int mapped = 0;

  if (n < 0)
    failed("pgtbl failed");
  for (int i = 0; i < n; i++)
    if (ents[i].va >= base && ents[i].va < base + len)
      mapped++;
  return mapped;
}

int
main(void)
{
  char *p;
  int f0, pid, status;

  f0 = freemem();
  if (f0 <= NRESERVE + 16)
    failed("not enough free memory to run the test");

  p = sbrklazy(NRESERVE * PGSIZE);
  if (p == SBRK_ERROR)
    failed("sbrklazy failed");

  // Reserving address space must not consume physical memory.
  if (freemem() != f0)
    failed("sbrklazy allocated physical memory");

  // A first read must fault in one zero-filled page.
  if (p[0] != 0)
    failed("a lazily allocated page is not zero filled");
  if (freemem() != f0 - 1)
    failed("touching one page did not allocate exactly one page");

  // A write must fault in exactly one more page.
  p[PGSIZE] = 7;
  if (p[PGSIZE] != 7)
    failed("write to a lazily allocated page did not take effect");
  if (freemem() != f0 - 2)
    failed("touching a second page did not allocate exactly one more page");

  // Untouched pages must not be mapped.
  if (mapped_in((uint64)p, (uint64)NRESERVE * PGSIZE) != 2)
    failed("pgtbl shows mapped pages for untouched lazy memory");

  // The parent's untouched pages stay untouched across fork, and the child
  // may fault in its own copy of one of them.
  pid = fork();
  if (pid < 0)
    failed("fork failed");
  if (pid == 0) {
    if (p[2 * PGSIZE] != 0)
      failed("child: lazily allocated page is not zero filled");
    p[2 * PGSIZE] = 9;
    if (p[2 * PGSIZE] != 9)
      failed("child: write to a lazily allocated page failed");
    exit(0);
  }
  if (wait(&status) < 0)
    failed("wait failed");
  if (status != 0)
    failed("child reported an error");

  // The child's page is gone, and the parent never touched page 2.
  if (mapped_in((uint64)p, (uint64)NRESERVE * PGSIZE) != 2)
    failed("the child's fault changed the parent's page table");
  if (freemem() < f0 - 3)
    failed("the child's pages were not freed on exit (leak)");

  // An address above p->sz must still be rejected, even though the kernel
  // hands out pages on demand.
  pid = fork();
  if (pid < 0)
    failed("fork failed");
  if (pid == 0) {
    *(volatile char *)(p + 2 * NRESERVE * PGSIZE) = 1;
    exit(0);
  }
  if (wait(&status) < 0)
    failed("wait failed");
  if (status == 0)
    failed("writing above p->sz succeeded (demand paging is too permissive)");

  printf("t_lazy: OK\n");
  exit(0);
}
