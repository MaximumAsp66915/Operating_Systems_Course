// t_sem: counting-semaphore semantics.
//
// semget() creates a semaphore with an initial count, semwait() takes a
// token (blocking when the count is zero) and sempost() returns one.
// semctl(SEM_STAT) exposes the count and the number of blocked waiters, so
// the test can see that waiters really block and that a post hands its token
// to exactly one of them.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/hw7.h"
#include "user/user.h"

static struct seminfo si;

static void
failed(const char *msg)
{
  printf("t_sem: FAILED: %s\n", msg);
  exit(1);
}

static void
expect(int cond, const char *msg)
{
  if (!cond)
    failed(msg);
}

static void
stat_of(int id, struct seminfo *s, const char *msg)
{
  if (semctl(id, SEM_STAT, s) != 0)
    failed(msg);
}

// Busy polling would be unfair to the child; pause(1) lets it run.
static void
wait_nwait(int id, int want, const char *msg)
{
  struct seminfo s;
  int i;

  for (i = 0; i < 600; i++) {
    if (semctl(id, SEM_STAT, &s) != 0)
      failed(msg);
    if (s.nwait == want)
      return;
    pause(1);
  }
  failed(msg);
}

int
main(void)
{
  int id, id2, pid, r, st, fds[2];
  int key = 0x5a5a;

  // ---- creation and the initial count ---------------------------------
  id = semget(IPC_PRIVATE, 2, IPC_CREAT);
  expect(id >= 0, "semget(IPC_PRIVATE, 2, IPC_CREAT) failed");
  stat_of(id, &si, "SEM_STAT failed");
  expect(si.value == 2 && si.nwait == 0 && si.npost == 0 && si.nwaits == 0,
         "a fresh semaphore does not have the requested state");

  // ---- the fast path does not sleep -----------------------------------
  expect(semwait(id) == 0, "semwait with a token failed");
  expect(semwait(id) == 0, "second semwait with a token failed");
  stat_of(id, &si, "SEM_STAT failed");
  expect(si.value == 0 && si.nwait == 0 && si.nwaits == 0,
         "taking available tokens blocked or miscounted");

  // ---- post accumulates when nobody is waiting ------------------------
  expect(sempost(id) == 0, "sempost failed");
  expect(sempost(id) == 0, "sempost failed");
  stat_of(id, &si, "SEM_STAT failed");
  expect(si.value == 2 && si.npost == 2, "posts were not counted");

  // ---- a wait with no token blocks until a post arrives ---------------
  expect(semwait(id) == 0 && semwait(id) == 0, "draining the tokens failed");
  if (pipe(fds) < 0)
    failed("pipe failed");
  pid = fork();
  if (pid < 0)
    failed("fork failed");
  if (pid == 0) {
    close(fds[0]);
    r = semwait(id);
    if (write(fds[1], &r, sizeof(r)) != sizeof(r))
      failed("child: cannot report its result");
    close(fds[1]);
    exit(0);
  }
  close(fds[1]);

  wait_nwait(id, 1, "the child did not block in semwait");
  stat_of(id, &si, "SEM_STAT failed");
  expect(si.nwaits == 1, "a blocking semwait was not counted");

  expect(sempost(id) == 0, "sempost to wake the child failed");
  if (read(fds[0], &r, sizeof(r)) != sizeof(r))
    failed("the child never returned from semwait");
  close(fds[0]);
  expect(r == 0, "the woken child did not get the token");
  if (wait(&st) < 0 || st != 0)
    failed("the child did not exit cleanly");
  stat_of(id, &si, "SEM_STAT failed");
  expect(si.value == 0 && si.nwait == 0, "the token was counted twice");

  // ---- keys: find, create, exclusive create ---------------------------
  id2 = semget(key, 7, IPC_CREAT);
  expect(id2 >= 0, "semget with a key failed");
  expect(semget(key, 0, 0) == id2, "an existing key was not found");
  expect(semget(key, 0, IPC_CREAT | IPC_EXCL) == -1,
         "IPC_CREAT|IPC_EXCL found an existing semaphore");
  expect(semget(key + 1, 0, 0) == -1,
         "a missing key was found without IPC_CREAT");
  expect(semget(key + 2, 0, IPC_CREAT) >= 0,
         "IPC_CREAT did not create a semaphore");
  stat_of(id2, &si, "SEM_STAT failed");
  expect(si.value == 7, "a keyed semaphore lost its initial value");

  // ---- argument checking ---------------------------------------------
  expect(semget(IPC_PRIVATE, -1, IPC_CREAT) == -1,
         "semget accepted a negative initial value");
  expect(semget(IPC_PRIVATE, 0, 0) == -1,
         "semget without IPC_CREAT created a semaphore");
  expect(semwait(NSEM) == -1, "semwait accepted an invalid id");
  expect(semwait(-1) == -1, "semwait accepted a negative id");
  expect(sempost(NSEM) == -1, "sempost accepted an invalid id");
  expect(semctl(NSEM, SEM_STAT, &si) == -1,
         "semctl accepted an invalid id");
  expect(semctl(id, 99, &si) == -1, "semctl accepted an unknown command");
  expect(semctl(id, SEM_STAT, (void *)1) == -1,
         "semctl accepted an invalid user buffer");

  printf("t_sem: OK\n");
  exit(0);
}
