#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "vm.h"

uint64
sys_exit(void)
{
  int n;
  argint(0, &n);
  kexit(n);
  return 0;
}

uint64
sys_getpid(void)
{
  return myproc()->pid;
}

uint64
sys_fork(void)
{
  return kfork();
}

uint64
sys_wait(void)
{
  uint64 p;
  argaddr(0, &p);
  return kwait(p);
}

uint64
sys_sbrk(void)
{
  uint64 addr;
  int t;
  int n;

  argint(0, &n);
  argint(1, &t);
  addr = myproc()->sz;

  if(t == SBRK_EAGER || n < 0) {
    if(growproc(n) < 0) {
      return -1;
    }
  } else {
    if(addr + n < addr)
      return -1;
    if(addr + n > TRAPFRAME)
      return -1;
    myproc()->sz += n;
  }
  return addr;
}

uint64
sys_pause(void)
{
  int n;
  uint ticks0;

  argint(0, &n);
  if(n < 0)
    n = 0;
  acquire(&tickslock);
  ticks0 = ticks;
  while(ticks - ticks0 < n){
    if(killed(myproc())){
      release(&tickslock);
      return -1;
    }
    sleep_on(&ticks, &tickslock);
  }
  release(&tickslock);
  return 0;
}

uint64
sys_kill(void)
{
  int pid;

  argint(0, &pid);
  return kkill(pid);
}

uint64
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}

uint64
sys_power(void)
{
  int a, b;
  uint32 r = 1;

  argint(0, &a);
  argint(1, &b);
  while(b-- > 0)
    r *= a;
  return r;
}

uint64
sys_getpinfo(void)
{
    uint64 user_addr;
    int max;
    argaddr(0, &user_addr);
    argint(1, &max);
    return getpinfo(user_addr, max);
}

uint64
sys_killtree(void)
{
    int pid;
    argint(0, &pid);
    return killtree(pid);
}

uint64
sys_freemem(void)
{
  return freemem();
}

// int pgtbl(int pid, struct pgtbl_ent *buf, int max)
uint64
sys_pgtbl(void)
{
  int pid, max;
  uint64 buf;

  argint(0, &pid);
  argaddr(1, &buf);
  argint(2, &max);
  return proc_pgtbl(pid, buf, max);
}

// int mprotect(void *addr, int len, int prot)
uint64
sys_mprotect(void)
{
  uint64 addr;
  int len, prot;
  struct proc *p = myproc();

  argaddr(0, &addr);
  argint(1, &len);
  argint(2, &prot);
  return vm_mprotect(p->pagetable, p->sz, addr, len, prot);
}

uint64
sys_semget(void)
{
  int key, value, flags;

  argint(0, &key);
  argint(1, &value);
  argint(2, &flags);
  return ksemget(key, value, flags);
}

uint64
sys_semwait(void)
{
  int id;

  argint(0, &id);
  return ksemwait(id);
}

uint64
sys_sempost(void)
{
  int id;

  argint(0, &id);
  return ksempost(id);
}

uint64
sys_semctl(void)
{
  int id, cmd;
  uint64 addr;

  argint(0, &id);
  argint(1, &cmd);
  argaddr(2, &addr);
  return ksemctl(id, cmd, addr);
}

uint64
sys_baralloc(void)
{
  int n;

  argint(0, &n);
  return kbaralloc(n);
}

uint64
sys_barwait(void)
{
  int id;

  argint(0, &id);
  return kbarwait(id);
}

uint64
sys_barfree(void)
{
  int id;

  argint(0, &id);
  return kbarfree(id);
}

uint64
sys_barstat(void)
{
  int id;
  uint64 addr;

  argint(0, &id);
  argaddr(1, &addr);
  return kbarstat(id, addr);
}
