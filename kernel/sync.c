
#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
#include "hw7.h"

struct sem {
  struct spinlock lock;
  int used;
  int deleted;
  int key;
  int value;
  int ngranted;
  int nwait;
  int npost;
  int nwaits;
  struct proc *head; 
  struct proc *tail;
};

struct bar {
  struct spinlock lock;
  int used;
  int n;
  int arrivals;
  int nwait;
  int gen;
  int broken_gen;
  struct proc *head;
  struct proc *tail;
};

static struct spinlock semtable_lock;
static struct sem sems[NSEM];
static struct bar bars[NBAR];

void
syncinit(void)
{
  initlock(&semtable_lock, "semtable");
  for(int i = 0; i < NSEM; i++)
    initlock(&sems[i].lock, "sem");
  for(int i = 0; i < NBAR; i++)
    initlock(&bars[i].lock, "barrier");
}

static void
push_q(struct proc **head, struct proc **tail, struct proc *p)
{
  p->qnext = 0;
  p->qprev = *tail;
  if(*tail)
    (*tail)->qnext = p;
  else
    *head = p;
  *tail = p;
  p->qin = 1;
}

static void
remove_q(struct proc **head, struct proc **tail, struct proc *p)
{
  if(!p->qin)
    return;
  if(p->qprev)
    p->qprev->qnext = p->qnext;
  else
    *head = p->qnext;
  if(p->qnext)
    p->qnext->qprev = p->qprev;
  else
    *tail = p->qprev;
  p->qprev = p->qnext = 0;
  p->qin = 0;
}

static struct proc*
pop_q(struct proc **head, struct proc **tail)
{
  struct proc *p = *head;

  if(p)
    remove_q(head, tail, p);
  return p;
}

// ---- semaphore -----------------------------------------------------------

static struct sem*
sem_lookup(int id)
{
  if(id < 0 || id >= NSEM)
    return 0;
  struct sem *s = &sems[id];
  acquire(&s->lock);
  if(!s->used || s->deleted){
    release(&s->lock);
    return 0;
  }
  return s;
}


static void
sem_grant_head(struct sem *s)
{
  struct proc *w = pop_q(&s->head, &s->tail);

  if(w == 0)
    return;
  s->nwait--;
  w->semgrant = 1;
  s->ngranted++;
  wakeup(&w->waitchan);
}


static void
sem_free_if_idle(struct sem *s)
{
  if(s->deleted && s->nwait == 0 && s->ngranted == 0)
    s->used = 0;
}

int
ksemget(int key, int value, int flags)
{
  if(value < 0 || (flags & ~(IPC_CREAT | IPC_EXCL)) != 0)
    return -1;

  acquire(&semtable_lock);
  if(key != IPC_PRIVATE){
    for(int i = 0; i < NSEM; i++){
      struct sem *s = &sems[i];
      acquire(&s->lock);
      if(s->used && s->key == key){
        int r = (s->deleted || (flags & IPC_EXCL)) ? -1 : i;
        release(&s->lock);
        release(&semtable_lock);
        return r;
      }
      release(&s->lock);
    }
  }

  if(flags & IPC_CREAT){
    for(int i = 0; i < NSEM; i++){
      struct sem *s = &sems[i];
      acquire(&s->lock);
      if(!s->used){
        s->used = 1;
        s->deleted = 0;
        s->key = key;
        s->value = value;
        s->ngranted = s->nwait = s->npost = s->nwaits = 0;
        s->head = s->tail = 0;
        release(&s->lock);
        release(&semtable_lock);
        return i;
      }
      release(&s->lock);
    }
  }
  release(&semtable_lock);
  return -1;
}

int
ksemwait(int id)
{
  struct proc *p = myproc();
  struct sem *s = sem_lookup(id);

  if(s == 0)
    return -1;
  if(killed(p)){
    release(&s->lock);
    return -1;
  }

  if(s->head == 0 && s->value > s->ngranted){
    s->value--;
    release(&s->lock);
    return 0;
  }

  p->semgrant = 0;
  push_q(&s->head, &s->tail, p);
  s->nwait++;
  s->nwaits++;

  for(;;){
    if(s->deleted || killed(p))
      break;
    if(p->semgrant){
      p->semgrant = 0;
      s->ngranted--;
      s->value--;
      release(&s->lock);
      return 0;
    }
    prepare_sleep(&p->waitchan);
    release(&s->lock);
    sleep();
    acquire(&s->lock);
  }

  if(p->qin){
    remove_q(&s->head, &s->tail, p);
    s->nwait--;
  }
  if(p->semgrant){
    p->semgrant = 0;
    s->ngranted--;
    if(!s->deleted)
      sem_grant_head(s);
  }
  sem_free_if_idle(s);
  release(&s->lock);
  return -1;
}

int
ksempost(int id)
{
  struct sem *s = sem_lookup(id);

  if(s == 0)
    return -1;
  s->npost++;
  s->value++;
  sem_grant_head(s);
  release(&s->lock);
  return 0;
}

int
ksemctl(int id, int cmd, uint64 addr)
{
  struct sem *s = sem_lookup(id);
  struct seminfo info;

  if(s == 0)
    return -1;

  switch(cmd){
  case SEM_RMID:
    s->deleted = 1;
    for(struct proc *w = s->head; w != 0; w = w->qnext)
      wakeup(&w->waitchan);
    sem_free_if_idle(s);
    release(&s->lock);
    return 0;

  case SEM_STAT:
    info.value = s->value;
    info.nwait = s->nwait;
    info.npost = s->npost;
    info.nwaits = s->nwaits;
    release(&s->lock);
    return copyout(myproc()->pagetable, addr, (char *)&info, sizeof(info));

  default:
    release(&s->lock);
    return -1;
  }
}

// ---- barrier -------------------------------------------------------------

static struct bar*
bar_lookup(int id)
{
  if(id < 0 || id >= NBAR)
    return 0;
  struct bar *b = &bars[id];
  acquire(&b->lock);
  if(!b->used){
    release(&b->lock);
    return 0;
  }
  return b;
}

static void
bar_end_round(struct bar *b, int broken)
{
  struct proc *w;

  b->arrivals = 0;
  b->gen++;
  if(broken)
    b->broken_gen = b->gen;
  while((w = pop_q(&b->head, &b->tail)) != 0){
    b->nwait--;
    w->berr = broken;
    wakeup(&w->waitchan);
  }
}

int
kbaralloc(int n)
{
  if(n < 1 || n > NPROC)
    return -1;

  for(int i = 0; i < NBAR; i++){
    struct bar *b = &bars[i];
    acquire(&b->lock);
    if(!b->used){
      b->used = 1;
      b->n = n;
      b->arrivals = b->nwait = b->gen = 0;
      b->broken_gen = -1;
      b->head = b->tail = 0;
      release(&b->lock);
      return i;
    }
    release(&b->lock);
  }
  return -1;
}

int
kbarwait(int id)
{
  struct proc *p = myproc();
  struct bar *b = bar_lookup(id);

  if(b == 0)
    return -1;
  if(killed(p)){
    if(b->arrivals > 0)
      bar_end_round(b, 1);
    release(&b->lock);
    return -1;
  }

  int mygen = b->gen;
  p->berr = 0;
  if(++b->arrivals == b->n){
    bar_end_round(b, 0);
    release(&b->lock);
    return 0;
  }

  push_q(&b->head, &b->tail, p);
  b->nwait++;

  while(p->qin && b->gen == mygen){
    if(killed(p)){
      bar_end_round(b, 1);
      break;
    }
    prepare_sleep(&p->waitchan);
    release(&b->lock);
    sleep();
    acquire(&b->lock);
  }

  release(&b->lock);
  return p->berr ? -1 : 0;
}

int
kbarfree(int id)
{
  struct bar *b = bar_lookup(id);

  if(b == 0)
    return -1;
  if(b->nwait != 0 || b->arrivals != 0){
    release(&b->lock);
    return -1;
  }
  b->used = 0;
  release(&b->lock);
  return 0;
}

int
kbarstat(int id, uint64 addr)
{
  struct bar *b = bar_lookup(id);
  struct barinfo info;

  if(b == 0)
    return -1;
  info.n = b->n;
  info.arrivals = b->arrivals;
  info.nwait = b->nwait;
  info.gen = b->gen;
  release(&b->lock);
  return copyout(myproc()->pagetable, addr, (char *)&info, sizeof(info));
}
