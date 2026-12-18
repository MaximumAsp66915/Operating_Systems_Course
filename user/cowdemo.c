
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/hw5.h"

#define PGSIZE 4096

int
show_page(char *name, int pid, uint64 va)
{
  struct pgtbl_ent entries[32];
  int n, i;

  printf("\n%s page table (PID %d):\n", name, pid);

  n = pgtbl(pid, entries, 32);
  if(n < 0){
    printf("pgtbl failed\n");
    return -1;
  }

  for(i = 0; i < n; i++){
    if(entries[i].va == va){
      printf("VA: 0x%lx  PA: 0x%lx  FLAGS: 0x%lx\n", entries[i].va, entries[i].pa, entries[i].flags);
      return 0;
    }
  }

  printf("Address not found in page table\n");
  return -1;
}

int
main(void)
{
  volatile int *x;
  int pid;

  x = (int*)sbrk(PGSIZE);
  if(x == (int*)SBRK_ERROR){
    printf("sbrk failed\n");
    exit(1);
  }

  *x = 100;

  printf("\n===== COW DEMO =====\n");
  printf("Initial value: %d\n", *x);
  printf("Virtual address: 0x%p\n", x);
  show_page("Parent before fork", getpid(), (uint64)x);

  printf("Free memory before fork: %d\n", freemem());
  pid = fork();

  if(pid < 0){
    printf("fork failed\n");
    exit(1);
  }

  if(pid == 0){
    printf("Free memory immediatly after fork: %d\n", freemem());
    printf("\n[CHILD]\n");
    printf("Child before write: %d\n", *x);

    show_page("Child before write", getpid(), (uint64)x);

    printf("Child writes 200...\n");
    *x = 200;

    printf("Child value: %d\n", *x);
    show_page("Child after write", getpid(), (uint64)x);

    printf("Free memory after child write: %d\n", freemem());
    exit(0);
  }

  wait(0);

  printf("\n[PARENT]\n");
  printf("Parent value: %d\n", *x);
  show_page("Parent after child exit", getpid(), (uint64)x);

  printf("Free memory after child exit: %d\n", freemem());

  printf("\nExpected: parent value remains 100.\n");
  exit(0);
}
