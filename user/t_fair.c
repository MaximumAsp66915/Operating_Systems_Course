// t_fair: FIFO handoff, and what happens to waiters that die or are removed.
//
// Strict FIFO matters: a token posted to a semaphore must go to the process
// that has been waiting the longest, not to whichever process runs first.
// The test queues four children in a known order and lets each one hand the
// token to the next, so the order of the recorded ids is the winner order.
//
// It also checks two things that are easy to get wrong:
//   - a process killed while it has been chosen must not keep the token,
//   - semctl(SEM_RMID) wakes blocked waiters with -1.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/hw7.h"
#include "user/user.h"

#define N 4

struct shared {
  int pos;
  int order[N];
  int succ;     // children that returned 0 from semwait
  int rmid_ret; // what the waiter saw when its semaphore was removed
};

static struct shared *sh;

static void
failed(const char *msg)
{
  printf("t_fair: FAILED: %s\n", msg);
  exit(1);
}

static void
wait_nwait(int id, int want, const char *msg)
{
  struct seminfo si;
  int i;

  for (i = 0; i < 600; i++) {
    if (semctl(id, SEM_STAT, &si) != 0)
      failed(msg);
    if (si.nwait == want)
      return;
    pause(1);
  }
  failed(msg);
}

static void
fifo_order(void)
{
  struct seminfo si;
  int id, pid, st, i;

  memset(sh, 0, sizeof(*sh));
  id = semget(IPC_PRIVATE, 0, IPC_CREAT);
  if (id < 0)
    failed("semget failed");

  // Queue the children one at a time and wait until each one is blocked,
  // so the FIFO order is exactly 0, 1, 2, 3.
  for (i = 0; i < N; i++) {
    pid = fork();
    if (pid < 0)
      failed("fork failed");
    if (pid == 0) {
      int k;

      if (semwait(id) != 0)
        exit(1);
      k = sh->pos;
      sh->order[k] = i;
      sh->pos = k + 1;
      // Pass the token on.  Every child posts, so the last post just
      // leaves one extra token in the counter (checked below).
      if (sempost(id) != 0)
        exit(1);
      exit(0);
    }
    wait_nwait(id, i + 1, "a child did not block in semwait");
  }

  if (sempost(id) != 0)
    failed("sempost failed");

  for (i = 0; i < N; i++) {
    if (wait(&st) < 0)
      failed("wait failed");
    if (st != 0)
      failed("a child reported an error");
  }

  if (sh->pos != N)
    failed("not every child acquired the semaphore");
  for (i = 0; i < N; i++)
    if (sh->order[i] != i)
      failed("a sempost woke the wrong waiter (FIFO order is broken)");

  // One post from the parent plus one from each child; four waits consume
  // four of them.
  if (semctl(id, SEM_STAT, &si) != 0 || si.value != 1 || si.nwait != 0)
    failed("the token count is wrong after a FIFO handoff");
  if (semctl(id, SEM_RMID, 0) != 0)
    failed("semctl(SEM_RMID) failed");
}

// A process that has been chosen but is killed before it runs must give the
// token back: exactly one of the two waiters still succeeds, and no token is
// lost (one post is left over).
static void
killed_grantee(void)
{
  struct seminfo si;
  int id, a, b, st, i;

  sh->succ = 0;
  id = semget(IPC_PRIVATE, 0, IPC_CREAT);
  if (id < 0)
    failed("semget failed");

  for (i = 0; i < 2; i++) {
    int pid = fork();

    if (pid < 0)
      failed("fork failed");
    if (pid == 0) {
      if (semwait(id) == 0)
        sh->succ++;
      exit(0);
    }
    if (i == 0)
      a = pid;
    else
      b = pid;
  }
  wait_nwait(id, 2, "the two children did not block");

  // Kill the oldest waiter and only then post.  Whether the dead child is
  // still the queue head or has already removed itself, the other child
  // must end up with the token and one post must stay available.
  if (kill(a) != 0)
    failed("kill failed");
  if (sempost(id) != 0 || sempost(id) != 0)
    failed("sempost failed");

  if (wait(&st) < 0 || wait(&st) < 0)
    failed("wait failed");
  (void)b;

  if (sh->succ != 1)
    failed("a killed waiter consumed a token or the survivor lost it");
  if (semctl(id, SEM_STAT, &si) != 0)
    failed("SEM_STAT failed");
  if (si.value != 1 || si.nwait != 0)
    failed("the token of a killed waiter was lost");
  if (semctl(id, SEM_RMID, 0) != 0)
    failed("semctl(SEM_RMID) failed");
}

// Removing a semaphore wakes its waiters with -1 and the name can be reused.
static void
remove_with_waiter(void)
{
  struct seminfo si;
  int id, id2, pid, st, key = 0x4242;

  sh->rmid_ret = 12345;
  id = semget(key, 0, IPC_CREAT);
  if (id < 0)
    failed("semget failed");

  pid = fork();
  if (pid < 0)
    failed("fork failed");
  if (pid == 0) {
    sh->rmid_ret = semwait(id);
    exit(0);
  }
  wait_nwait(id, 1, "the child did not block");
  if (semctl(id, SEM_RMID, 0) != 0)
    failed("semctl(SEM_RMID) with a waiter failed");
  if (wait(&st) < 0)
    failed("wait failed");
  if (st != 0)
    failed("the removed waiter exited abnormally");
  if (sh->rmid_ret != -1)
    failed("a waiter of a removed semaphore did not get -1");
  if (semctl(id, SEM_STAT, &si) != -1)
    failed("SEM_STAT still works on a removed semaphore");

  id2 = semget(key, 9, IPC_CREAT);
  if (id2 < 0)
    failed("the key of a removed semaphore cannot be reused");
  if (semctl(id2, SEM_STAT, &si) != 0 || si.value != 9)
    failed("the reused semaphore has the wrong value");
  if (semctl(id2, SEM_RMID, 0) != 0)
    failed("semctl(SEM_RMID) failed");
}

// Killing every waiter must not burn the tokens that nobody consumed.
static void
kill_all_waiters(void)
{
  struct seminfo si;
  int id, pids[2], st, i;

  id = semget(IPC_PRIVATE, 0, IPC_CREAT);
  if (id < 0)
    failed("semget failed");
  for (i = 0; i < 2; i++) {
    pids[i] = fork();
    if (pids[i] < 0)
      failed("fork failed");
    if (pids[i] == 0) {
      semwait(id);
      exit(0);
    }
  }
  wait_nwait(id, 2, "the children did not block");
  if (kill(pids[0]) != 0 || kill(pids[1]) != 0)
    failed("kill failed");
  for (i = 0; i < 600; i++) {
    if (semctl(id, SEM_STAT, &si) != 0)
      failed("SEM_STAT failed");
    if (si.nwait == 0)
      break;
    pause(1);
  }
  if (si.nwait != 0)
    failed("killed waiters stayed in the semaphore queue");
  for (i = 0; i < 2; i++)
    if (wait(&st) < 0)
      failed("wait failed");

  if (sempost(id) != 0)
    failed("sempost failed");
  if (semctl(id, SEM_STAT, &si) != 0 || si.value != 1)
    failed("a post was lost after the waiters died");
  if (semwait(id) != 0)
    failed("the leftover token could not be taken");
  if (semctl(id, SEM_STAT, &si) != 0 || si.value != 0)
    failed("the leftover token was counted twice");
  if (semctl(id, SEM_RMID, 0) != 0)
    failed("semctl(SEM_RMID) failed");
}

int
main(void)
{
  int shmid;

  shmid = shmget(IPC_PRIVATE, PGSIZE, IPC_CREAT);
  if (shmid < 0)
    failed("shmget failed");
  sh = (struct shared *)shmat(shmid, 0);
  if (sh == (struct shared *)-1)
    failed("shmat failed");

  fifo_order();
  killed_grantee();
  remove_with_waiter();
  kill_all_waiters();

  shmdt(sh);
  if (shmctl(shmid, IPC_RMID, 0) != 0)
    failed("shmctl(IPC_RMID) failed");

  printf("t_fair: OK\n");
  exit(0);
}
