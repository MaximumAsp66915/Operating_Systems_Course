// t_cowfork: copy-on-write fork.
//
// After fork() the child must share the parent's physical pages instead of
// copying them.  The first write by either process must give that process a
// private copy and leave the other one untouched.  Read-only text pages stay
// read-only: writing to them still kills the process.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/hw6.h"
#include "user/user.h"

#define MAXENTS 512

static struct pgtbl_ent ents[MAXENTS];

static void
failed(const char *msg)
{
  printf("t_cowfork: FAILED: %s\n", msg);
  exit(1);
}

// Physical address currently mapped at va in this process, or 0.
static uint64
pa_of(uint64 va)
{
  int n = pgtbl(getpid(), ents, MAXENTS);

  if (n < 0)
    failed("pgtbl failed");
  for (int i = 0; i < n; i++)
    if (ents[i].va == va)
      return ents[i].pa;
  return 0;
}

static void
text_page_stays_read_only(void)
{
  int pid, status;

  pid = fork();
  if (pid < 0)
    failed("fork failed (text page test)");
  if (pid == 0) {
    // The program text starts at address 0 and is not writable.  A correct
    // kernel kills this child; a kernel that marks text COW and lets the
    // write through would return 0 here.
    *(volatile char *)0 = 1;
    exit(0);
  }
  if (wait(&status) < 0)
    failed("wait failed (text page test)");
  if (status == 0)
    failed("writing the text page succeeded (it must stay read-only)");
}

int
main(void)
{
  char *p, *q;
  int pid, status;
  int fds[2];
  uint64 pa;

  // ---- one page: child writes, parent keeps the original ---------------
  p = sbrk(PGSIZE);
  if (p == SBRK_ERROR)
    failed("sbrk failed");
  p[0] = 'A';
  pa = pa_of((uint64)p);
  if (pa == 0)
    failed("pgtbl does not report the page");

  if (pipe(fds) < 0)
    failed("pipe failed");

  pid = fork();
  if (pid < 0)
    failed("fork failed");

  if (pid == 0) {
    uint64 pa_parent, pa_child;

    close(fds[1]);
    if (read(fds[0], &pa_parent, sizeof(pa_parent)) != sizeof(pa_parent))
      failed("child: cannot read the parent's physical address");
    close(fds[0]);

    // Before any write the child must share the parent's physical page.
    pa_child = pa_of((uint64)p);
    if (pa_child != pa_parent)
      failed("child: page is not shared with the parent before writing");
    if (p[0] != 'A')
      failed("child: shared page does not contain the parent's data");

    // The write must trigger a copy.
    p[0] = 'X';
    if (p[0] != 'X')
      failed("child: write did not take effect");
    pa_child = pa_of((uint64)p);
    if (pa_child == pa_parent)
      failed("child: write did not produce a private physical page");

    exit(0);
  }

  close(fds[0]);
  if (write(fds[1], &pa, sizeof(pa)) != sizeof(pa))
    failed("parent: cannot send its physical address");
  close(fds[1]);

  if (wait(&status) < 0)
    failed("wait failed");
  if (status != 0)
    failed("child reported an error");

  if (p[0] != 'A')
    failed("parent: the child's write modified the parent's page");
  if (pa_of((uint64)p) != pa)
    failed("parent: the child's write remapped the parent's page");

  p[0] = 'Y';
  if (p[0] != 'Y')
    failed("parent: write after fork failed");

  // ---- several pages: only the written page is copied ------------------
  q = sbrk(8 * PGSIZE);
  if (q == SBRK_ERROR)
    failed("sbrk failed");
  for (int i = 0; i < 8; i++)
    q[i * PGSIZE] = 'a' + i;

  pid = fork();
  if (pid < 0)
    failed("fork failed");
  if (pid == 0) {
    for (int i = 0; i < 8; i++)
      if (q[i * PGSIZE] != 'a' + i)
        failed("child: inherited page has the wrong content");
    q[3 * PGSIZE] = 'Z';
    if (q[3 * PGSIZE] != 'Z')
      failed("child: write did not take effect");
    exit(0);
  }
  if (wait(&status) < 0)
    failed("wait failed");
  if (status != 0)
    failed("child reported an error");

  for (int i = 0; i < 8; i++)
    if (q[i * PGSIZE] != 'a' + i)
      failed("parent: a page changed although only the child wrote it");
  q[5 * PGSIZE] = 'P';
  if (q[5 * PGSIZE] != 'P')
    failed("parent: write after fork failed");

  // ---- text stays read-only across fork --------------------------------
  text_page_stays_read_only();

  printf("t_cowfork: OK\n");
  exit(0);
}
