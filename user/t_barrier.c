// t_barrier: reusable barrier, and the abandoned round when a party dies.
//
// baralloc(n) creates a barrier for n processes.  barwait() blocks until all
// n have arrived, releases them all, and the barrier can be used again for
// the next round.  Each round here uses two rendezvous: one to make sure
// everybody has written its round number, and one to make sure nobody
// starts the next round while somebody is still checking.
//
// If a party is killed while a round is pending, the round must be abandoned
// (everybody gets -1) instead of leaving the survivors blocked forever.
#include "kernel/types.h"
#include "kernel/param.h"
#include "kernel/stat.h"
#include "kernel/hw7.h"
#include "user/user.h"

#define NPARTY 4
#define NROUND 5

struct shared {
  int round[NPARTY];
  int errors;
  int survivor; // return value seen by the process that outlives its peer
  int fresh[2]; // results of a new round after a broken one
};

static struct shared *sh;

static void
failed(const char *msg)
{
  printf("t_barrier: FAILED: %s\n", msg);
  exit(1);
}

static void
barstat_of(int id, struct barinfo *bi, const char *msg)
{
  if (barstat(id, bi) != 0)
    failed(msg);
}

static void
wait_arrivals(int id, int want, const char *msg)
{
  struct barinfo bi;
  int i;

  for (i = 0; i < 600; i++) {
    if (barstat(id, &bi) != 0)
      failed(msg);
    if (bi.nwait == want)
      return;
    pause(1);
  }
  failed(msg);
}

static void
reusable(void)
{
  struct barinfo bi;
  int id, pid, st, i, j;

  memset(sh, 0, sizeof(*sh));
  id = baralloc(NPARTY);
  if (id < 0)
    failed("baralloc failed");

  for (i = 0; i < NPARTY; i++) {
    pid = fork();
    if (pid < 0)
      failed("fork failed");
    if (pid == 0) {
      for (int r = 1; r <= NROUND; r++) {
        sh->round[i] = r;
        if (barwait(id) != 0) {
          sh->errors++;
          exit(1);
        }
        // All parties must have arrived before anyone is released.
        for (j = 0; j < NPARTY; j++)
          if (sh->round[j] != r)
            sh->errors++;
        // Do not race ahead into round r+1 while others still check.
        if (barwait(id) != 0) {
          sh->errors++;
          exit(1);
        }
      }
      exit(0);
    }
  }

  for (i = 0; i < NPARTY; i++) {
    if (wait(&st) < 0)
      failed("wait failed");
    if (st != 0)
      failed("a party reported an error");
  }

  if (sh->errors != 0)
    failed("a party was released before every party had arrived");
  barstat_of(id, &bi, "barstat failed");
  if (bi.arrivals != 0 || bi.nwait != 0)
    failed("the barrier did not drain after the last round");
  if (bi.gen != 2 * NROUND)
    failed("the barrier did not complete every round");
  if (barfree(id) != 0)
    failed("barfree failed");
}

static void
broken_round(void)
{
  struct barinfo bi;
  int id, a, b, st, i, pid;

  id = baralloc(3);
  if (id < 0)
    failed("baralloc failed");

  for (i = 0; i < 2; i++) {
    pid = fork();
    if (pid < 0)
      failed("fork failed");
    if (pid == 0) {
      sh->survivor = barwait(id);
      exit(0);
    }
    if (i == 0)
      a = pid;
    else
      b = pid;
  }
  wait_arrivals(id, 2, "the two parties did not block at the barrier");

  // One party dies while the round is pending: the other must not hang.
  if (kill(a) != 0)
    failed("kill failed");
  if (wait(&st) < 0)
    failed("wait failed");
  if (wait(&st) < 0)
    failed("wait failed");
  (void)b;

  if (sh->survivor != -1)
    failed("a survivor of a broken round did not get -1");
  barstat_of(id, &bi, "barstat failed");
  if (bi.arrivals != 0 || bi.nwait != 0)
    failed("the barrier did not reset after the broken round");

  // The barrier must still be usable for a fresh round of three parties.
  for (i = 0; i < 2; i++) {
    pid = fork();
    if (pid < 0)
      failed("fork failed");
    if (pid == 0) {
      sh->fresh[i] = barwait(id);
      exit(0);
    }
  }
  if (barwait(id) != 0)
    failed("the barrier did not work after a broken round");
  for (i = 0; i < 2; i++)
    if (wait(&st) < 0 || st != 0)
      failed("a party of the fresh round failed");
  for (i = 0; i < 2; i++)
    if (sh->fresh[i] != 0)
      failed("a party of the fresh round did not return 0");

  if (barfree(id) != 0)
    failed("barfree failed");
}

int
main(void)
{
  struct barinfo bi;
  int shmid;

  shmid = shmget(IPC_PRIVATE, PGSIZE, IPC_CREAT);
  if (shmid < 0)
    failed("shmget failed");
  sh = (struct shared *)shmat(shmid, 0);
  if (sh == (struct shared *)-1)
    failed("shmat failed");

  if (baralloc(0) != -1)
    failed("baralloc accepted zero parties");
  if (baralloc(NPROC + 1) != -1)
    failed("baralloc accepted more parties than processes");
  if (barwait(999) != -1)
    failed("barwait accepted an invalid id");
  if (barfree(999) != -1)
    failed("barfree accepted an invalid id");
  if (barstat(999, &bi) != -1)
    failed("barstat accepted an invalid id");

  reusable();
  broken_round();

  shmdt(sh);
  if (shmctl(shmid, IPC_RMID, 0) != 0)
    failed("shmctl(IPC_RMID) failed");

  printf("t_barrier: OK\n");
  exit(0);
}
