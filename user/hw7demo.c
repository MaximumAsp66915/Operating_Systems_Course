
#include "kernel/types.h"
#include "kernel/hw7.h"
#include "user/user.h"

static void
die(const char *msg)
{
  printf("hw7demo: %s failed\n", msg);
  exit(1);
}

static int
spawn(void)
{
  int pid = fork();
  if(pid < 0)
    die("fork");
  return pid;
}

static void
wait_nwait(int id, int want)
{
  struct seminfo si;

  for(;;){
    if(semctl(id, SEM_STAT, &si) != 0)
      die("SEM_STAT");
    if(si.nwait == want)
      return;
    pause(1);
  }
}

static void
show(int id)
{
  struct seminfo si;

  if(semctl(id, SEM_STAT, &si) != 0)
    die("SEM_STAT");
  printf("  value=%d nwait=%d npost=%d nwaits=%d\n",
         si.value, si.nwait, si.npost, si.nwaits);
}

static void
race(void)
{
  int shmid = shmget(IPC_PRIVATE, PGSIZE, IPC_CREAT);
  volatile int *counter = shmat(shmid, 0);
  if(shmid < 0 || counter == (void *)-1)
    die("shm");

  for(int locked = 0; locked <= 1; locked++){
    int mutex = semget(IPC_PRIVATE, 1, IPC_CREAT);
    *counter = 0;
    for(int c = 0; c < 2; c++){
      if(spawn() == 0){
        for(int i = 0; i < 20; i++){
          if(locked)
            semwait(mutex);
          int v = *counter;
          pause(1);
          *counter = v + 1;
          if(locked)
            sempost(mutex);
        }
        exit(0);
      }
    }
    wait(0);
    wait(0);
    printf("%s semaphore: counter=%d (expected 40)\n",
           locked ? "with" : "without", *counter);
    semctl(mutex, SEM_RMID, 0);
  }
  shmdt((void *)counter);
  shmctl(shmid, IPC_RMID, 0);
}

static void
waiter(int id, int i)
{
  if(spawn() == 0){
    int r = semwait(id);
    printf("  child %d: semwait returned %d\n", i, r);
    exit(0);
  }
}

static void
sem(void)
{
  int id = semget(IPC_PRIVATE, 0, IPC_CREAT);

  for(int i = 0; i < 2; i++){
    waiter(id, i);
    wait_nwait(id, i + 1);
  }
  printf("two children are blocked:\n");
  show(id);
  for(int i = 0; i < 2; i++){
    printf("sempost\n");
    sempost(id);
    wait(0);
    show(id);
  }
  semctl(id, SEM_RMID, 0);
}

static void
fifo(void)
{
  int id = semget(IPC_PRIVATE, 0, IPC_CREAT);

  for(int i = 0; i < 4; i++){
    waiter(id, i);
    wait_nwait(id, i + 1);
  }
  printf("queued 0 1 2 3; three posts:\n");
  for(int i = 0; i < 3; i++){
    sempost(id);
    wait(0);
  }
  show(id);
  printf("SEM_RMID with one waiter left:\n");
  semctl(id, SEM_RMID, 0);
  wait(0);
}

static void
bar(void)
{
  int id = baralloc(3);
  struct barinfo bi;

  for(int i = 0; i < 3; i++){
    if(spawn() == 0){
      for(int r = 1; r <= 3; r++){
        pause(5 * i + 1);
        printf("  party %d arrives, round %d\n", i, r);
        if(barwait(id) != 0)
          exit(1);
        pause(5 * i + 1);
        printf("  party %d passed round %d\n", i, r);
        if(barwait(id) != 0)
          exit(1);
      }
      exit(0);
    }
  }
  for(int i = 0; i < 3; i++)
    wait(0);

  printf("broken round: kill one of two waiting parties\n");
  int victim = 0;
  for(int i = 0; i < 2; i++){
    int pid = spawn();
    if(pid == 0){
      int r = barwait(id);
      printf("  survivor: barwait returned %d\n", r);
      exit(0);
    }
    if(i == 0)
      victim = pid;
  }
  do {
    pause(1);
    barstat(id, &bi);
  } while(bi.nwait != 2);
  kill(victim);
  wait(0);
  wait(0);
  barstat(id, &bi);
  printf("  after: arrivals=%d nwait=%d gen=%d\n", bi.arrivals, bi.nwait, bi.gen);
  barfree(id);
}

int
main(int argc, char *argv[])
{
  if(argc == 2 && strcmp(argv[1], "race") == 0)
    race();
  else if(argc == 2 && strcmp(argv[1], "sem") == 0)
    sem();
  else if(argc == 2 && strcmp(argv[1], "fifo") == 0)
    fifo();
  else if(argc == 2 && strcmp(argv[1], "bar") == 0)
    bar();
  else
    printf("usage: hw7demo race|sem|fifo|bar\n");
  exit(0);
}
