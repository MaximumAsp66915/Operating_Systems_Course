// t_mutex: a semaphore used as a mutex over homework 5 shared memory.
//
// Four children each add to one shared 64-bit counter inside a critical
// section.  The counter update is deliberately non-atomic on the source
// level, so a correct implementation must end at exactly 4*ROUNDS.  Each
// child also checks an "inside" flag: if two processes are ever inside the
// critical section at the same time, the mutex is broken.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/hw7.h"
#include "user/user.h"

#define NCHILD 4
#define ROUNDS 300

struct shared {
  long counter;
  int inside;   // must never be 1 when another process enters
  int overlaps; // number of times the flag was already set
};

static void
failed(const char *msg)
{
  printf("t_mutex: FAILED: %s\n", msg);
  exit(1);
}

int
main(void)
{
  struct shared *sh;
  struct seminfo si;
  int id, shmid, pid, st, i, k;

  shmid = shmget(IPC_PRIVATE, PGSIZE, IPC_CREAT);
  if (shmid < 0)
    failed("shmget failed");
  sh = (struct shared *)shmat(shmid, 0);
  if (sh == (struct shared *)-1)
    failed("shmat failed");
  sh->counter = 0;
  sh->inside = 0;
  sh->overlaps = 0;

  id = semget(IPC_PRIVATE, 1, IPC_CREAT);
  if (id < 0)
    failed("semget failed");

  for (i = 0; i < NCHILD; i++) {
    pid = fork();
    if (pid < 0)
      failed("fork failed");
    if (pid == 0) {
      for (k = 0; k < ROUNDS; k++) {
        if (semwait(id) != 0)
          failed("child: semwait failed");
        if (sh->inside)
          sh->overlaps++;
        sh->inside = 1;
        // The first few rounds sleep inside the critical section, so the
        // other children really do block on the mutex and the counter
        // update is exposed to contention.
        if (k < 4)
          pause(1);
        for (volatile int j = 0; j < 40; j++)
          ;
        sh->counter = sh->counter + 1;
        sh->inside = 0;
        if (sempost(id) != 0)
          failed("child: sempost failed");
      }
      exit(0);
    }
  }

  for (i = 0; i < NCHILD; i++) {
    if (wait(&st) < 0)
      failed("wait failed");
    if (st != 0)
      failed("a child reported an error");
  }

  if (sh->overlaps != 0)
    failed("two processes were inside the critical section at once");
  if (sh->counter != (long)NCHILD * ROUNDS)
    failed("the shared counter lost updates (mutual exclusion failed)");
  if (sh->inside != 0)
    failed("the inside flag was not cleared");

  if (semctl(id, SEM_STAT, &si) != 0)
    failed("SEM_STAT failed");
  if (si.value != 1 || si.nwait != 0)
    failed("the mutex did not end with its single token free");
  if (si.nwaits == 0)
    failed("no child ever had to wait for the mutex");

  shmdt(sh);
  if (shmctl(shmid, IPC_RMID, 0) != 0)
    failed("shmctl(IPC_RMID) failed");
  if (semctl(id, SEM_RMID, 0) != 0)
    failed("semctl(SEM_RMID) failed");

  printf("t_mutex: OK\n");
  exit(0);
}
