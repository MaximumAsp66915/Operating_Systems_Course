// user/hw5demo.c -- demo for the HW5 video (pgtbl + sbrklazy, mprotect, SysV shm)
#include "kernel/types.h"
#include "kernel/hw5.h"
#include "user/user.h"

#define MAXENT 128

static struct pgtbl_ent ents[MAXENT];

static int
dump(char *title, int pid)
{
  int n = pgtbl(pid, ents, MAXENT);
  printf("== %s: %d leaf pages\n", title, n);
  for(int i = 0; i < n; i++){
    int f = (int)ents[i].flags;
    printf("   va=%p pa=%p flags=%x  %c%c%c%c%s\n",
           (void*)ents[i].va, (void*)ents[i].pa, f,
           (f & 0x2) ? 'r' : '-', (f & 0x4) ? 'w' : '-',
           (f & 0x8) ? 'x' : '-', (f & 0x10) ? 'u' : '-',
           (ents[i].flags & PTE_SHM) ? "  [SHM]" : "");
  }
  return n;
}

int
main(void)
{
  int me = getpid();

  // ---------------------------------------------------------------- 1. pgtbl + sbrklazy
  printf("\n##### 1. pgtbl and lazy allocation\n");
  int n0 = dump("initial", me);
  char *lazy = sbrklazy(4 * PGSIZE);          // grows sz only, no PTEs yet
  int n1 = pgtbl(me, ents, MAXENT);
  printf("after sbrklazy(4 pages): %d -> %d leaves (lazy pages are NOT listed)\n", n0, n1);
  lazy[0] = 1;                                // first touch -> page fault -> kalloc
  lazy[2 * PGSIZE] = 1;
  int n2 = pgtbl(me, ents, MAXENT);
  printf("after touching 2 of them: %d leaves (+%d)\n", n2, n2 - n1);
  printf("pgtbl with a 1-entry buffer returns %d; unknown pid returns %d\n",
         pgtbl(me, ents, 1), pgtbl(9999, ents, MAXENT));

  // ---------------------------------------------------------------- 2. mprotect
  printf("\n##### 2. mprotect\n");
  char *pg = sbrk(PGSIZE);
  pg[0] = 'A';
  printf("mprotect(PROT_READ)               = %d\n", mprotect(pg, PGSIZE, PROT_READ));
  int fds[2];
  pipe(fds);
  write(fds[1], "x", 1);
  printf("kernel copyout into that page     = read() returned %d (expect -1)\n",
         read(fds[0], pg, 1));
  close(fds[0]); close(fds[1]);
  printf("bad args: unaligned=%d  W-without-R=%d  lazy page=%d  past sz=%d (all expect -1)\n",
         mprotect(pg + 1, PGSIZE, PROT_READ), mprotect(pg, PGSIZE, PROT_WRITE),
         mprotect(lazy + 3 * PGSIZE, PGSIZE, PROT_READ), mprotect(pg + PGSIZE, PGSIZE, PROT_READ));
  int pid = fork();
  if(pid == 0){
    printf("child: writing to the read-only page...\n");
    pg[0] = 'B';
    printf("child: NOT REACHED\n");
    exit(0);
  }
  int st;
  wait(&st);
  printf("parent: child died with status %d (store page fault)\n", st);
  printf("mprotect(R|W) again = %d, ", mprotect(pg, PGSIZE, PROT_READ | PROT_WRITE));
  pg[0] = 'C';
  printf("write works: %c\n", pg[0]);

  // ---------------------------------------------------------------- 3. shared memory
  printf("\n##### 3. SysV shared memory\n");
  // warm-up: the first attach allocates a page-table page that lives until exit,
  // so do it once before measuring freemem().
  int w = shmget(IPC_PRIVATE, PGSIZE, 0);
  char *wa = shmat(w, 0);
  shmdt(wa);
  shmctl(w, IPC_RMID, 0);

  int m0 = freemem();
  int id = shmget(0x5eed, 2 * PGSIZE, IPC_CREAT);
  printf("shmget(key)=%d, again with IPC_EXCL=%d (expect -1), lookup by key=%d\n",
         id, shmget(0x5eed, 1, IPC_CREAT | IPC_EXCL), shmget(0x5eed, 1, 0));
  char *a = shmat(id, 0);
  printf("shmat -> %p\n", a);
  strcpy(a, "hello from parent");
  dump("parent after shmat", me);

  pid = fork();
  if(pid == 0){
    printf("child  : inherited attachment at same va %p says: %s\n", a, a);
    strcpy(a + 100, "child was here");
    char *b = shmat(id, 0);                  // second, independent attachment
    printf("child  : second shmat -> %p, sees: %s\n", b, b + 100);
    exit(0);
  }
  wait(0);
  printf("parent : sees child's write: %s\n", a + 100);

  shmdt(a);
  printf("shmctl(IPC_RMID)=%d, shmat on removed id=%p (expect 0xffff...)\n",
         shmctl(id, IPC_RMID, 0), shmat(id, 0));
  int m1 = freemem();
  printf("freemem before=%d after=%d -> %s\n", m0, m1, m0 == m1 ? "OK, no leak" : "LEAK");
  exit(0);
}
