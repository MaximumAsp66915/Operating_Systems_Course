// t_shm: checks the SysV-style shared-memory system calls.
//
// Verifies shmget()/shmat()/shmdt()/shmctl(), that two segments do not
// alias, that a forked child inherits the parent's attachments and sees
// the same physical pages, that a process can attach one segment more
// than once, and that key-based lookup and IPC_EXCL behave as expected.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/hw5.h"
#include "user/user.h"

static void
failed(const char *msg)
{
  printf("t_shm: FAILED: %s\n", msg);
  exit(1);
}

int
main(void)
{
  int id, id2, id3, id4;
  char *a, *b, *c;
  int pid, status;

  id = shmget(IPC_PRIVATE, 2 * PGSIZE, IPC_CREAT);
  if (id < 0)
    failed("shmget(IPC_PRIVATE) failed");

  a = shmat(id, 0);
  if (a == (char *)-1 || a == 0)
    failed("shmat failed");
  if ((uint64)a % PGSIZE != 0)
    failed("shmat returned an unaligned address");

  a[0] = 'h';
  a[1] = 'e';
  a[2] = 'l';
  a[3] = 'l';
  a[4] = 'o';
  if (a[0] != 'h' || a[4] != 'o')
    failed("shared memory is not readable and writable");

  id2 = shmget(IPC_PRIVATE, 2 * PGSIZE, IPC_CREAT);
  if (id2 < 0 || id2 == id)
    failed("shmget did not create a distinct segment");

  b = shmat(id2, 0);
  if (b == (char *)-1 || b == 0 || b == a)
    failed("shmat returned the same address for two segments");
  b[0] = 'B';
  if (a[0] != 'h')
    failed("two different segments alias each other");

  // fork() inherits the attachments and shares the physical pages.
  pid = fork();
  if (pid < 0)
    failed("fork failed");
  if (pid == 0) {
    if (a[0] != 'h')
      failed("the child does not see the parent's data");
    a[1] = 'X';

    c = shmat(id, 0);
    if (c == (char *)-1 || c == a)
      failed("the child could not attach the same segment twice");
    if (c[0] != 'h')
      failed("the second attachment does not see the data");
    c[2] = 'Y';
    if (shmdt(c) != 0)
      failed("shmdt failed in the child");
    exit(0);
  }
  if (wait(&status) < 0)
    failed("wait failed");
  if (status != 0)
    failed("the child reported an error");
  if (a[1] != 'X' || a[2] != 'Y')
    failed("writes in the child are not visible in the parent");

  // Key-based lookup.
  id3 = shmget(1234, PGSIZE, IPC_CREAT);
  if (id3 < 0)
    failed("shmget(key) failed");
  id4 = shmget(1234, PGSIZE, IPC_CREAT);
  if (id4 != id3)
    failed("shmget(key) did not return the existing segment");
  if (shmget(1234, PGSIZE, IPC_CREAT | IPC_EXCL) != -1)
    failed("IPC_CREAT|IPC_EXCL must fail for an existing key");
  if (shmget(4321, PGSIZE, 0) != -1)
    failed("shmget must fail for a missing key without IPC_CREAT");

  if (shmdt(a) != 0)
    failed("shmdt(a) failed");
  if (shmdt(b) != 0)
    failed("shmdt(b) failed");
  if (shmdt(a) != -1)
    failed("shmdt must fail for an address that is not attached");
  if (shmctl(id, IPC_RMID, 0) != 0)
    failed("shmctl(id, IPC_RMID) failed");
  if (shmctl(id2, IPC_RMID, 0) != 0)
    failed("shmctl(id2, IPC_RMID) failed");
  if (shmctl(id3, IPC_RMID, 0) != 0)
    failed("shmctl(id3, IPC_RMID) failed");

  printf("t_shm: OK\n");
  exit(0);
}
