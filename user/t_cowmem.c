// t_cowmem: physical-memory accounting for copy-on-write fork.
//
// fork() must not duplicate the parent's pages: the child's address space
// costs almost nothing until it writes.  Every page the child does write
// gets its own copy, and all of it must come back when the child exits.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/hw6.h"
#include "user/user.h"

#define NPAGES 64

static void
failed(const char *msg)
{
  printf("t_cowmem: FAILED: %s\n", msg);
  exit(1);
}

static void
sync_read(int fd, const char *msg)
{
  char c;

  if (read(fd, &c, 1) != 1)
    failed(msg);
}

static void
sync_write(int fd, const char *msg)
{
  char c = 1;

  if (write(fd, &c, 1) != 1)
    failed(msg);
}

int
main(void)
{
  char *p;
  int f0, f1, fshared, fwritten, fafter;
  int pid, status, i;
  int ack[2], go[2];

  f0 = freemem();
  if (f0 <= NPAGES)
    failed("not enough free memory to run the test");

  p = sbrk(NPAGES * PGSIZE);
  if (p == SBRK_ERROR)
    failed("sbrk failed");
  for (i = 0; i < NPAGES; i++)
    p[i * PGSIZE] = (char)(i + 1);

  f1 = freemem();
  if (f1 > f0 - NPAGES)
    failed("eager sbrk did not allocate one page per page");

  if (pipe(ack) < 0 || pipe(go) < 0)
    failed("pipe failed");

  pid = fork();
  if (pid < 0)
    failed("fork failed");

  if (pid == 0) {
    // ---- child ----
    close(ack[0]);
    close(go[1]);

    // Reading shared pages must not allocate anything.
    for (i = 0; i < NPAGES; i++)
      if (p[i * PGSIZE] != (char)(i + 1))
        failed("child: inherited page has the wrong content");
    sync_write(ack[1], "child: cannot report readiness");
    sync_read(go[0], "child: parent did not continue");

    // Writing every page must give each one a private copy.
    for (i = 0; i < NPAGES; i++)
      p[i * PGSIZE] = 'B';
    for (i = 0; i < NPAGES; i++)
      if (p[i * PGSIZE] != 'B')
        failed("child: write did not take effect");
    sync_write(ack[1], "child: cannot report the writes");
    sync_read(go[0], "child: parent did not continue (2)");

    exit(0);
  }

  // ---- parent ----
  close(ack[1]);
  close(go[0]);

  sync_read(ack[0], "parent: child did not become ready");
  fshared = freemem();
  if (fshared < f1 - 12)
    failed("fork duplicated the parent's pages (fork must be copy-on-write)");
  sync_write(go[1], "parent: cannot release the child");

  sync_read(ack[0], "parent: child did not write");
  fwritten = freemem();
  if (fwritten > f1 - NPAGES / 2)
    failed("the child's writes did not allocate private pages");
  if (fwritten < f1 - NPAGES - 32)
    failed("the child allocated far more pages than it wrote");
  sync_write(go[1], "parent: cannot release the child (2)");

  if (wait(&status) < 0)
    failed("wait failed");
  if (status != 0)
    failed("child reported an error");

  // The child's copies and page tables must be gone.
  fafter = freemem();
  if (fafter < f1 - 4)
    failed("the child's exit did not free its memory (leak)");

  for (i = 0; i < NPAGES; i++)
    if (p[i * PGSIZE] != (char)(i + 1))
      failed("parent: the child's writes modified the parent's pages");

  printf("t_cowmem: OK\n");
  exit(0);
}
