// kernel/shm.c -- SysV-style shared memory for xv6-riscv (HW5, practical Q1)
//
// Lock order:  p->lock  ->  shmlock  ->  kmem.lock
// (freeproc()/kfork() call into this file with a p->lock held; nothing in this
//  file ever takes a p->lock while holding shmlock.)

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
#include "hw5.h"

// Not every defs.h declares walk(); a second, identical declaration is harmless.
extern pte_t *walk(pagetable_t, uint64, int);

// Virtual-address window for attachments: above p->sz, below TRAMPOLINE.
#define SHM_VA_BASE 0x30000000UL
#define SHM_VA_TOP  0x3F000000UL

struct shmseg {
  int used;
  int key;
  int npages;
  int deleted;            // IPC_RMID seen while still attached
  int natt;               // number of ATTACHMENTS (not processes)
  uint64 pages[NSHMPAGES]; // physical addresses, owned by the segment
};

static struct shmseg shmsegs[NSHM];
static struct spinlock shmlock;

void
shminit(void)
{
  initlock(&shmlock, "shmlock");
}

// Free the physical pages and clear the slot. shmlock must be held.
static void
shm_destroy(struct shmseg *s)
{
  for(int i = 0; i < s->npages; i++)
    kfree((void*)s->pages[i]);
  memset(s, 0, sizeof(*s));
}

static int
shm_ismapped(pagetable_t pt, uint64 va)
{
  pte_t *pte = walk(pt, va, 0);
  return pte != 0 && (*pte & PTE_V) != 0;
}

// First-fit search for npages unmapped pages inside the window.
// Returns 0 if there is no hole.
static uint64
shm_find_hole(struct proc *p, int npages)
{
  uint64 lo = SHM_VA_BASE;
  uint64 len = (uint64)npages * PGSIZE;

  if(PGROUNDUP(p->sz) > lo)
    lo = PGROUNDUP(p->sz);

  for(uint64 va = lo; va + len <= SHM_VA_TOP; ){
    int j;
    for(j = 0; j < npages; j++)
      if(shm_ismapped(p->pagetable, va + (uint64)j * PGSIZE))
        break;
    if(j == npages)
      return va;
    va += (uint64)(j + 1) * PGSIZE;   // skip past the page that blocked us
  }
  return 0;
}

// int shmget(int key, int size, int flag)
uint64
sys_shmget(void)
{
  int key, size, flag, i, j;
  struct shmseg *s;

  argint(0, &key);
  argint(1, &size);
  argint(2, &flag);

  if(size <= 0 || size > NSHMPAGES * PGSIZE)
    return -1;
  int npages = (size + PGSIZE - 1) / PGSIZE;

  acquire(&shmlock);

  if(key != IPC_PRIVATE){
    // existing segment with this key? (segments marked deleted are invisible)
    for(i = 0; i < NSHM; i++){
      s = &shmsegs[i];
      if(s->used && !s->deleted && s->key == key){
        release(&shmlock);
        if((flag & IPC_CREAT) && (flag & IPC_EXCL))
          return -1;
        return i;
      }
    }
    if(!(flag & IPC_CREAT)){
      release(&shmlock);
      return -1;
    }
  }

  // create a new segment
  for(i = 0; i < NSHM; i++)
    if(!shmsegs[i].used)
      break;
  if(i == NSHM){
    release(&shmlock);
    return -1;
  }
  s = &shmsegs[i];

  for(j = 0; j < npages; j++){
    char *mem = kalloc();
    if(mem == 0){
      while(j-- > 0)
        kfree((void*)s->pages[j]);
      memset(s, 0, sizeof(*s));
      release(&shmlock);
      return -1;
    }
    memset(mem, 0, PGSIZE);
    s->pages[j] = (uint64)mem;
  }
  s->used = 1;
  s->key = key;
  s->npages = npages;
  s->deleted = 0;
  s->natt = 0;

  release(&shmlock);
  return i;
}

// void *shmat(int shmid, void *addr [, int flag])   (flag is ignored)
uint64
sys_shmat(void)
{
  int shmid, i, k;
  uint64 addr, va;
  struct proc *p = myproc();
  struct shmseg *s;
  struct shmatt *slot = 0;

  argint(0, &shmid);
  argaddr(1, &addr);

  if(shmid < 0 || shmid >= NSHM)
    return -1;

  acquire(&shmlock);
  s = &shmsegs[shmid];
  if(!s->used || s->deleted)
    goto fail;

  for(i = 0; i < NSHMATT; i++){
    if(!p->shm[i].used){
      slot = &p->shm[i];
      break;
    }
  }
  if(slot == 0)
    goto fail;

  if(addr == 0){
    va = shm_find_hole(p, s->npages);
    if(va == 0)
      goto fail;
  } else {
    uint64 len = (uint64)s->npages * PGSIZE;
    if(addr % PGSIZE != 0 ||
       addr < SHM_VA_BASE || addr >= SHM_VA_TOP || addr + len > SHM_VA_TOP ||
       addr < PGROUNDUP(p->sz))
      goto fail;
    // mappages() panics on a remap, so look first.
    for(k = 0; k < s->npages; k++)
      if(shm_ismapped(p->pagetable, addr + (uint64)k * PGSIZE))
        goto fail;
    va = addr;
  }

  for(k = 0; k < s->npages; k++){
    if(mappages(p->pagetable, va + (uint64)k * PGSIZE, PGSIZE, s->pages[k],
                PTE_R | PTE_W | PTE_U | PTE_SHM) < 0){
      uvmunmap(p->pagetable, va, k, 0);   // undo the k pages we did map
      goto fail;
    }
  }

  slot->used = 1;
  slot->shmid = shmid;
  slot->va = va;
  slot->npages = s->npages;
  s->natt++;
  release(&shmlock);
  return va;

fail:
  release(&shmlock);
  return -1;
}

// int shmdt(void *addr)
uint64
sys_shmdt(void)
{
  uint64 va;
  struct proc *p = myproc();

  argaddr(0, &va);

  acquire(&shmlock);
  for(int i = 0; i < NSHMATT; i++){
    struct shmatt *a = &p->shm[i];
    if(a->used && a->va == va){
      struct shmseg *s = &shmsegs[a->shmid];
      uvmunmap(p->pagetable, a->va, a->npages, 0);   // do_free = 0: pages belong to the segment
      memset(a, 0, sizeof(*a));
      s->natt--;
      if(s->deleted && s->natt == 0)
        shm_destroy(s);
      release(&shmlock);
      return 0;
    }
  }
  release(&shmlock);
  return -1;
}

// int shmctl(int shmid, int cmd, void *buf)   (only IPC_RMID is supported)
uint64
sys_shmctl(void)
{
  int shmid, cmd;
  struct shmseg *s;

  argint(0, &shmid);
  argint(1, &cmd);

  if(cmd != IPC_RMID || shmid < 0 || shmid >= NSHM)
    return -1;

  acquire(&shmlock);
  s = &shmsegs[shmid];
  if(!s->used || s->deleted){
    release(&shmlock);
    return -1;
  }
  if(s->natt == 0)
    shm_destroy(s);
  else
    s->deleted = 1;      // the last shmdt()/exit frees it
  release(&shmlock);
  return 0;
}

// Called from kfork() after uvmcopy(): give the child the same attachments,
// mapping the SAME physical pages at the SAME virtual addresses.
// On failure the entries copied so far are left in child->shm; the caller's
// freeproc() -> shm_exit() cleans them up.
int
fork_shm(struct proc *parent, struct proc *child)
{
  for(int i = 0; i < NSHMATT; i++){
    struct shmatt *a = &parent->shm[i];
    if(!a->used)
      continue;

    acquire(&shmlock);
    struct shmseg *s = &shmsegs[a->shmid];
    int k;
    for(k = 0; k < a->npages; k++){
      uint64 va = a->va + (uint64)k * PGSIZE;
      if(mappages(child->pagetable, va, PGSIZE, s->pages[k],
                  PTE_R | PTE_W | PTE_U | PTE_SHM) < 0)
        break;
    }
    if(k < a->npages){
      uvmunmap(child->pagetable, a->va, k, 0);
      release(&shmlock);
      return -1;
    }
    child->shm[i] = *a;
    s->natt++;
    release(&shmlock);
  }
  return 0;
}

// Detach everything p has attached. Must run while p->pagetable is still intact,
// i.e. BEFORE proc_freepagetable() (freewalk() panics on leftover leaf PTEs) and,
// in exec(), before the old page table is replaced.
void
shm_exit(struct proc *p)
{
  for(int i = 0; i < NSHMATT; i++){
    struct shmatt *a = &p->shm[i];
    if(!a->used)
      continue;

    acquire(&shmlock);
    struct shmseg *s = &shmsegs[a->shmid];
    uvmunmap(p->pagetable, a->va, a->npages, 0);
    s->natt--;
    if(s->deleted && s->natt == 0)
      shm_destroy(s);
    release(&shmlock);
    memset(a, 0, sizeof(*a));
  }
}
