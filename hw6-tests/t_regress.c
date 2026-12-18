// t_regress: homework 5 features must keep working under the new kernel.
//
//   - pgtbl() still walks the page table and reports sane leaves,
//   - mprotect() still changes permissions, and granting write access to a
//     copy-on-write page must break the sharing (copy it) immediately,
//   - shared-memory pages (PTE_SHM) must NOT be treated as copy-on-write:
//     both processes keep seeing each other's writes.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/hw6.h"
#include "user/user.h"

#define MAXENTS 512

static struct pgtbl_ent ents[MAXENTS];

static void
failed(const char *msg)
{
  printf("t_regress: FAILED: %s\n", msg);
  exit(1);
}

static uint64
flags_of(uint64 va)
{
  int n = pgtbl(getpid(), ents, MAXENTS);

  if (n < 0)
    failed("pgtbl failed");
  for (int i = 0; i < n; i++)
    if (ents[i].va == va)
      return ents[i].flags;
  return 0;
}

static void
check_pgtbl(void)
{
  int n = pgtbl(getpid(), ents, MAXENTS);
  int i, j, text = 0, guard = 0;

  if (n <= 0)
    failed("pgtbl returned no entries");

  for (i = 0; i < n; i++) {
    if (ents[i].va % PGSIZE != 0 || ents[i].pa % PGSIZE != 0)
      failed("pgtbl returned an unaligned address");
    if ((ents[i].flags & PTE_V) == 0)
      failed("pgtbl returned an entry without PTE_V");
    if ((ents[i].flags & (PTE_R | PTE_W | PTE_X)) == 0)
      failed("pgtbl returned a non-leaf entry");
    for (j = 0; j < i; j++)
      if (ents[j].va == ents[i].va)
        failed("pgtbl returned a duplicate virtual address");

    if (ents[i].va == 0) {
      text = 1;
      if ((ents[i].flags & (PTE_R | PTE_X | PTE_U)) !=
          (PTE_R | PTE_X | PTE_U))
        failed("the text page is not readable, executable and user");
      if (ents[i].flags & PTE_W)
        failed("the text page is writable");
    }
    if ((ents[i].flags & PTE_U) == 0)
      guard = 1;
  }
  if (!text)
    failed("pgtbl did not report the text page at address 0");
  if (!guard)
    failed("pgtbl did not report the stack guard page");

  if (pgtbl(getpid(), ents, 1) != -1)
    failed("pgtbl must fail when the buffer is too small");
  if (pgtbl(99999, ents, MAXENTS) != -1)
    failed("pgtbl must fail for a nonexistent pid");
}

static void
check_mprotect(void)
{
  char *a;
  int pid, status;
  uint64 flags;

  a = sbrk(PGSIZE);
  if (a == SBRK_ERROR)
    failed("sbrk failed");
  a[0] = 'M';

  if (mprotect(a, PGSIZE, PROT_READ) != 0)
    failed("mprotect(PROT_READ) failed");
  flags = flags_of((uint64)a);
  if (flags & PTE_W)
    failed("mprotect(PROT_READ) left the page writable");
  if ((flags & PTE_R) == 0)
    failed("mprotect(PROT_READ) cleared PTE_R");

  if (mprotect(a, PGSIZE, PROT_READ | PROT_WRITE) != 0)
    failed("mprotect(PROT_READ|PROT_WRITE) failed");
  a[0] = 'N';
  if (a[0] != 'N')
    failed("write after mprotect(PROT_READ|PROT_WRITE) failed");

  // Invalid arguments must be rejected.
  if (mprotect(a + 1, PGSIZE, PROT_READ) != -1)
    failed("mprotect accepted an unaligned address");
  if (mprotect(a, PGSIZE, PROT_WRITE) != -1)
    failed("mprotect accepted PROT_WRITE without PROT_READ");
  if (mprotect(a, PGSIZE, PROT_NONE) != -1)
    failed("mprotect accepted PROT_NONE");
  if (mprotect(a, PGSIZE + 1, PROT_READ) != -1)
    failed("mprotect accepted an unaligned length");

  // After fork the page is copy-on-write.  Granting write access with
  // mprotect() must copy it right away: the child then writes without a
  // fault, so there would be no later chance to make the copy.
  a[0] = 'M';
  pid = fork();
  if (pid < 0)
    failed("fork failed");
  if (pid == 0) {
    if (mprotect(a, PGSIZE, PROT_READ | PROT_WRITE) != 0)
      failed("child: mprotect on a COW page failed");
    a[0] = 'C';
    if (a[0] != 'C')
      failed("child: write after mprotect on a COW page failed");
    exit(0);
  }
  if (wait(&status) < 0)
    failed("wait failed");
  if (status != 0)
    failed("child reported an error");
  if (a[0] != 'M')
    failed("mprotect(PROT_WRITE) did not break the COW sharing");
}

static void
check_shm(void)
{
  int id, f0, pid, status;
  char *s;

  f0 = freemem();
  id = shmget(IPC_PRIVATE, PGSIZE, IPC_CREAT);
  if (id < 0)
    failed("shmget failed");
  s = shmat(id, 0);
  if (s == (char *)-1)
    failed("shmat failed");
  s[0] = 'S';

  pid = fork();
  if (pid < 0)
    failed("fork failed");
  if (pid == 0) {
    if (s[0] != 'S')
      failed("child: shared segment does not contain the parent's data");
    s[0] = 'T';
    if (s[0] != 'T')
      failed("child: write to the shared segment failed");
    exit(0);
  }
  if (wait(&status) < 0)
    failed("wait failed");
  if (status != 0)
    failed("child reported an error");

  if (s[0] != 'T')
    failed("fork copied the shared segment (PTE_SHM pages must stay shared)");

  if (shmdt(s) != 0)
    failed("shmdt failed");
  if (shmctl(id, IPC_RMID, 0) != 0)
    failed("shmctl(IPC_RMID) failed");
  if (freemem() < f0 - 4)
    failed("the shared segment was not freed (leak)");
}

int
main(void)
{
  check_pgtbl();
  check_mprotect();
  check_shm();

  printf("t_regress: OK\n");
  exit(0);
}
