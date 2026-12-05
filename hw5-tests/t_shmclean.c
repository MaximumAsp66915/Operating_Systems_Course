// t_shmclean: checks reference counting and cleanup of shared memory.
//
// A child creates a segment, attaches it, touches its pages and calls
// IPC_RMID while still attached.  When the child exits, its attachment
// must be dropped and the segment's pages freed.  Running the same
// scenario twice must not leak, and IPC_RMID on a segment with no
// attachments must free its pages immediately.  Finally, a segment must
// survive until the last of several references disappears.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/hw5.h"
#include "user/user.h"

#define NPAGES 8

static void
failed(const char *msg)
{
  printf("t_shmclean: FAILED: %s\n", msg);
  exit(1);
}

static void
child_create_attach_rmid(void)
{
  int id, pid, status;
  char *a;

  pid = fork();
  if (pid < 0)
    failed("fork failed");
  if (pid == 0) {
    id = shmget(IPC_PRIVATE, NPAGES * PGSIZE, IPC_CREAT);
    if (id < 0)
      failed("shmget failed in the child");
    a = shmat(id, 0);
    if (a == (char *)-1 || a == 0)
      failed("shmat failed in the child");
    for (int i = 0; i < NPAGES; i++)
      a[i * PGSIZE] = (char)i;
    // Delete the segment while still attached: the pages must be freed
    // when the child exits and its attachment is dropped.
    if (shmctl(id, IPC_RMID, 0) != 0)
      failed("shmctl(IPC_RMID) failed in the child");
    exit(0);
  }
  if (wait(&status) < 0)
    failed("wait failed");
  if (status != 0)
    failed("the child reported an error");
}

int
main(void)
{
  int f0, f1, f2, f3, id, pid, status;
  char *a;

  f0 = freemem();
  if (f0 == 0)
    failed("freemem returned 0");

  // The same scenario twice: the second run must not leak.
  child_create_attach_rmid();
  f1 = freemem();
  child_create_attach_rmid();
  f2 = freemem();

  if (f1 != f2)
    failed("shared-memory pages leak when a process exits");
  if (f0 - f1 > 4)
    failed("too many pages were lost after the first child exited");

  // IPC_RMID with no attachments frees the pages immediately.
  id = shmget(IPC_PRIVATE, NPAGES * PGSIZE, IPC_CREAT);
  if (id < 0)
    failed("shmget failed");
  if (shmctl(id, IPC_RMID, 0) != 0)
    failed("shmctl(IPC_RMID) failed");
  f3 = freemem();
  if (f0 - f3 > 4)
    failed("IPC_RMID did not free the segment's pages");

  // A segment must survive until its last reference disappears.
  id = shmget(IPC_PRIVATE, PGSIZE, IPC_CREAT);
  if (id < 0)
    failed("shmget failed");
  a = shmat(id, 0);
  if (a == (char *)-1 || a == 0)
    failed("shmat failed");
  a[0] = 'R';

  pid = fork();
  if (pid < 0)
    failed("fork failed");
  if (pid == 0) {
    if (a[0] != 'R')
      failed("the child did not inherit the shared page");
    if (shmdt(a) != 0)
      failed("the child could not detach its inherited mapping");
    exit(0);
  }
  if (shmdt(a) != 0)
    failed("the parent could not detach");
  if (shmctl(id, IPC_RMID, 0) != 0)
    failed("shmctl(IPC_RMID) failed");
  if (wait(&status) < 0)
    failed("wait failed");
  if (status != 0)
    failed("the child reported an error");

  printf("t_shmclean: OK\n");
  exit(0);
}
