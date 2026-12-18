
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

#define PGSIZE 4096

int
main(void)
{
  char *mem;
  int i;

  printf("\n===== LAZY ALLOCATION DEMO =====\n");

  printf("Free memory before sbrklazy: %d\n", freemem());

  mem = sbrklazy(5 * PGSIZE);

  if(mem == (char*)SBRK_ERROR){
    printf("sbrklazy failed\n");
    exit(1);
  }

  printf("Requested 5 pages using sbrklazy.\n");
  printf("Free memory after request: %d\n", freemem());

  for(i = 0; i < 5; i++){
    printf("\nTouching page %d...\n", i + 1);

    mem[i * PGSIZE] = 'A' + i;

    printf("Value: %c\n", mem[i * PGSIZE]);
    printf("Free memory: %d\n", freemem());
  }

  printf("\nAll pages accessed.\n");
  exit(0);
}
