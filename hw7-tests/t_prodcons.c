// t_prodcons: bounded producer/consumer over homework 5 shared memory.
//
// Three producers and three consumers share a ring of B slots.  The empty,
// full and mutex semaphores do the coordination.  The test first proves that
// the buffer really fills up and blocks the producers (otherwise the
// semaphores are not blocking anyone), then lets the consumers run and
// checks that every produced item is consumed exactly once.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/hw7.h"
#include "user/user.h"

#define B 4        // ring capacity
#define NP 3       // producers
#define NC 3       // consumers
#define ITEMS 30   // items per producer
#define TOTAL (NP * ITEMS)

struct shared {
  int head, tail, count;
  int item[B];
  int seen[TOTAL];
  int bad; // overwrite, underflow, duplicate or out-of-range item
};

static struct shared *sh;
static int empty, full, mutex, gop, goc;

static void
failed(const char *msg)
{
  printf("t_prodcons: FAILED: %s\n", msg);
  exit(1);
}

static void
producer(int me)
{
  int i;

  if (semwait(gop) != 0)
    failed("producer: semwait(gop) failed");
  for (i = 0; i < ITEMS; i++) {
    if (semwait(empty) != 0)
      failed("producer: semwait(empty) failed");
    if (semwait(mutex) != 0)
      failed("producer: semwait(mutex) failed");
    sh->item[sh->head] = me * ITEMS + i; // dense id in [0, TOTAL)
    sh->head = (sh->head + 1) % B;
    sh->count++;
    if (sh->count > B)
      sh->bad++;
    if (sempost(mutex) != 0)
      failed("producer: sempost(mutex) failed");
    if (sempost(full) != 0)
      failed("producer: sempost(full) failed");
  }
}

static void
consumer(int me)
{
  int i, v;

  if (semwait(goc) != 0)
    failed("consumer: semwait(goc) failed");
  for (i = 0; i < ITEMS; i++) {
    if (semwait(full) != 0)
      failed("consumer: semwait(full) failed");
    if (semwait(mutex) != 0)
      failed("consumer: semwait(mutex) failed");
    v = sh->item[sh->tail];
    sh->tail = (sh->tail + 1) % B;
    sh->count--;
    if (sh->count < 0)
      sh->bad++;
    if (v < 0 || v >= TOTAL || sh->seen[v] != 0)
      sh->bad++;
    else
      sh->seen[v] = 1;
    if (sempost(mutex) != 0)
      failed("consumer: sempost(mutex) failed");
    if (sempost(empty) != 0)
      failed("consumer: sempost(empty) failed");
  }
  (void)me;
}

int
main(void)
{
  struct seminfo si;
  int shmid, pid, st, i;

  shmid = shmget(IPC_PRIVATE, PGSIZE, IPC_CREAT);
  if (shmid < 0)
    failed("shmget failed");
  sh = (struct shared *)shmat(shmid, 0);
  if (sh == (struct shared *)-1)
    failed("shmat failed");
  memset(sh, 0, sizeof(*sh));

  empty = semget(IPC_PRIVATE, B, IPC_CREAT);
  full = semget(IPC_PRIVATE, 0, IPC_CREAT);
  mutex = semget(IPC_PRIVATE, 1, IPC_CREAT);
  gop = semget(IPC_PRIVATE, 0, IPC_CREAT);
  goc = semget(IPC_PRIVATE, 0, IPC_CREAT);
  if (empty < 0 || full < 0 || mutex < 0 || gop < 0 || goc < 0)
    failed("semget failed");

  for (i = 0; i < NP + NC; i++) {
    pid = fork();
    if (pid < 0)
      failed("fork failed");
    if (pid == 0) {
      if (i < NP)
        producer(i);
      else
        consumer(i - NP);
      exit(0);
    }
  }

  // Let the producers run.  They must fill the ring and then block on
  // empty; if semwait never blocks, this wait times out.
  for (i = 0; i < NP; i++)
    if (sempost(gop) != 0)
      failed("sempost(gop) failed");
  for (i = 0; i < 600; i++) {
    if (semctl(empty, SEM_STAT, &si) != 0)
      failed("SEM_STAT(empty) failed");
    if (si.nwait == NP && semctl(full, SEM_STAT, &si) == 0 && si.value == B)
      break;
    pause(1);
  }
  if (i == 600)
    failed("the producers never blocked on a full buffer");

  // Let the consumers drain it.
  for (i = 0; i < NC; i++)
    if (sempost(goc) != 0)
      failed("sempost(goc) failed");

  for (i = 0; i < NP + NC; i++) {
    if (wait(&st) < 0)
      failed("wait failed");
    if (st != 0)
      failed("a producer or consumer reported an error");
  }

  if (sh->bad != 0)
    failed("the ring buffer was used incorrectly (overwrite/underflow/duplicate)");
  if (sh->count != 0 || sh->head != sh->tail)
    failed("the ring buffer did not end empty");
  for (i = 0; i < TOTAL; i++)
    if (sh->seen[i] != 1)
      failed("an item was lost or duplicated");

  // Every token must be back where it started.
  if (semctl(full, SEM_STAT, &si) != 0 || si.value != 0 || si.nwait != 0)
    failed("the full semaphore did not drain");
  if (semctl(empty, SEM_STAT, &si) != 0 || si.value != B || si.nwait != 0)
    failed("the empty semaphore did not return all tokens");
  if (semctl(mutex, SEM_STAT, &si) != 0 || si.value != 1 || si.nwait != 0)
    failed("the mutex semaphore did not end free");

  shmdt(sh);
  if (shmctl(shmid, IPC_RMID, 0) != 0)
    failed("shmctl(IPC_RMID) failed");

  printf("t_prodcons: OK\n");
  exit(0);
}
