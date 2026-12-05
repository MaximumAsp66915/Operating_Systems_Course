// t_mprotect: checks the mprotect() system call.
//
// Makes a heap page read-only, verifies that a user read still works,
// that the kernel refuses to copy data into the page, and that a child
// which writes the page is killed.  Then restores write permission and
// checks the invalid-argument cases.  Everything is checked through
// observable behaviour, so this test does not depend on pgtbl().
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/hw5.h"
#include "user/user.h"

static void
failed(const char *msg)
{
  printf("t_mprotect: FAILED: %s\n", msg);
  exit(1);
}

int
main(void)
{
  char *p;
  volatile char *vp;
  int pid, status;
  int fds[2];
  char c = 'x';

  p = sbrk(2 * PGSIZE);
  if (p == SBRK_ERROR)
    failed("sbrk failed");
  p[0] = 'A';
  p[PGSIZE] = 'B';

  // Make the first page read-only.
  if (mprotect(p, PGSIZE, PROT_READ) != 0)
    failed("mprotect(PROT_READ) failed");
  if (p[0] != 'A')
    failed("reading a read-only page failed");

  // The kernel must refuse to copy data into a read-only page.
  if (pipe(fds) < 0)
    failed("pipe failed");
  if (write(fds[1], &c, 1) != 1)
    failed("write to pipe failed");
  if (read(fds[0], p, 1) != -1)
    failed("read() must fail when copying into a read-only page");
  close(fds[0]);
  close(fds[1]);

  // A child that writes the read-only page must be killed.
  pid = fork();
  if (pid < 0)
    failed("fork failed");
  if (pid == 0) {
    vp = (volatile char *)p;
    vp[0] = 'Z';
    // If the write succeeded, protection is broken.
    exit(0);
  }
  if (wait(&status) < 0)
    failed("wait failed");
  if (status == 0)
    failed("a child could write a read-only page");

  // Restore write permission.
  if (mprotect(p, PGSIZE, PROT_READ | PROT_WRITE) != 0)
    failed("mprotect(PROT_READ|PROT_WRITE) failed");
  p[0] = 'C';
  if (p[0] != 'C')
    failed("writing a writable page failed");

  // An unmapped page inside the process size must be rejected.
  char *lz = sbrklazy(PGSIZE);
  if (lz == SBRK_ERROR)
    failed("sbrklazy failed");
  if (mprotect(lz, PGSIZE, PROT_READ) != -1)
    failed("mprotect must reject an unmapped page");

  // Invalid requests.
  if (mprotect(p + 1, PGSIZE, PROT_READ) != -1)
    failed("mprotect must reject an unaligned address");
  if (mprotect(p, PGSIZE + 1, PROT_READ) != -1)
    failed("mprotect must reject an unaligned length");
  if (mprotect(p, PGSIZE, PROT_WRITE) != -1)
    failed("mprotect must reject write without read");
  if (mprotect(p, PGSIZE, 0) != -1)
    failed("mprotect must reject zero permissions");
  if (mprotect((void *)0x3F000000UL, PGSIZE, PROT_READ) != -1)
    failed("mprotect must reject an unmapped range");
  if (mprotect(p, 100 * PGSIZE, PROT_READ) != -1)
    failed("mprotect must reject a range beyond the process size");

  printf("t_mprotect: OK\n");
  exit(0);
}
