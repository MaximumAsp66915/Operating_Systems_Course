// t_regress: homework 5 and 6 must keep working, and the new system calls
// must cooperate with them.
//
//   - pgtbl() still reports sane leaves (text read-only, guard page),
//   - mprotect() still changes permissions,
//   - copy-on-write fork still shares and then copies pages,
//   - demand paging still faults in one zero-filled page per touch,
//   - shared memory still survives fork,
//   - and semctl() must copy its struct into a copy-on-write page without
//     disturbing the parent (it uses copyout, which has to break COW).
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/hw7.h"
#include "user/user.h"

#define MAXENTS 512

static struct pgtbl_ent ents[MAXENTS];
static struct seminfo victim; // lives in .bss: copy-on-write after fork

static void
failed(const char *msg)
{
  printf("t_regress: FAILED: %s\n", msg);
  exit(1);
}

static int
nents(void)
{
  int n = pgtbl(getpid(), ents, MAXENTS);

  if (n <= 0)
    failed("pgtbl returned no entries");
  return n;
}

static uint64
pa_of(uint64 va)
{
  int n = nents();

  for (int i = 0; i < n; i++)
    if (ents[i].va == va)
      return ents[i].pa;
  return 0;
}

static void
check_pgtbl(void)
{
  int n = nents(), i, j, text = 0, guard = 0;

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
}

static void
check_mprotect(void)
{
  char *a = sbrk(PGSIZE);
  int n, i;
  uint64 flags = 0;

  if (a == SBRK_ERROR)
    failed("sbrk failed");
  a[0] = 'M';
  if (mprotect(a, PGSIZE, PROT_READ) != 0)
    failed("mprotect(PROT_READ) failed");
  n = nents();
  for (i = 0; i < n; i++)
    if (ents[i].va == (uint64)a)
      flags = ents[i].flags;
  if (flags & PTE_W)
    failed("mprotect(PROT_READ) left the page writable");
  if (mprotect(a, PGSIZE, PROT_READ | PROT_WRITE) != 0)
    failed("mprotect(PROT_READ|PROT_WRITE) failed");
}

static void
check_cow(void)
{
  char *p = sbrk(PGSIZE);
  uint64 pa, pa2;
  int pid, st, fds[2];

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
    close(fds[1]);
    if (p[0] != 'A')
      failed("child: the shared page has the wrong content");
    if (pa_of((uint64)p) != pa)
      failed("child: the page was copied before any write");
    close(fds[0]);
    p[0] = 'C';
    exit(0);
  }
  close(fds[0]);
  close(fds[1]);
  if (wait(&st) < 0 || st != 0)
    failed("the copy-on-write child failed");
  if (p[0] != 'A')
    failed("the child's write changed the parent's page");
  pa2 = pa_of((uint64)p);
  if (pa2 != pa)
    failed("the parent's page was remapped after the child wrote");
}

static void
check_lazy(void)
{
  char *p;
  int f0, f1;

  f0 = freemem();
  p = sbrklazy(16 * PGSIZE);
  if (p == SBRK_ERROR)
    failed("sbrklazy failed");
  if (freemem() != f0)
    failed("sbrklazy allocated physical memory");
  if (p[0] != 0)
    failed("a lazily allocated page is not zero filled");
  f1 = freemem();
  if (f1 != f0 - 1)
    failed("touching one lazy page did not allocate exactly one page");
}

static void
check_shm(void)
{
  int id, pid, st;
  char *s;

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
      failed("child: the shared segment lost its data");
    s[0] = 'T';
    exit(0);
  }
  if (wait(&st) < 0 || st != 0)
    failed("the shared-memory child failed");
  if (s[0] != 'T')
    failed("fork copied the shared segment");
  if (shmdt(s) != 0)
    failed("shmdt failed");
  if (shmctl(id, IPC_RMID, 0) != 0)
    failed("shmctl(IPC_RMID) failed");
}

// semctl(SEM_STAT) writes into a user buffer with copyout.  A child that has
// just forked shares its .bss pages copy-on-write, so the kernel must break
// the sharing before writing; otherwise the parent's global would change.
static void
check_copyout_cow(void)
{
  int id, pid, st;

  id = semget(IPC_PRIVATE, 5, IPC_CREAT);
  if (id < 0)
    failed("semget failed");
  victim.value = 111;
  victim.nwait = 222;

  pid = fork();
  if (pid < 0)
    failed("fork failed");
  if (pid == 0) {
    if (semctl(id, SEM_STAT, &victim) != 0)
      failed("child: SEM_STAT into a copy-on-write page failed");
    if (victim.value != 5)
      failed("child: SEM_STAT wrote the wrong value");
    exit(0);
  }
  if (wait(&st) < 0 || st != 0)
    failed("the SEM_STAT child failed");
  if (victim.value != 111 || victim.nwait != 222)
    failed("SEM_STAT wrote into the parent's page through the COW mapping");
  if (semctl(id, SEM_RMID, 0) != 0)
    failed("semctl(SEM_RMID) failed");
}

int
main(void)
{
  check_pgtbl();
  check_mprotect();
  check_cow();
  check_lazy();
  check_shm();
  check_copyout_cow();

  printf("t_regress: OK\n");
  exit(0);
}
