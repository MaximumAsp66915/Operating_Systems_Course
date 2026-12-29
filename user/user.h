#define SBRK_ERROR ((char *)-1)

struct stat;
struct pinfo;
struct pgtbl_ent;
struct seminfo;
struct barinfo;

// system calls
int fork(void);
int exit(int) __attribute__((noreturn));
int wait(int*);
int pipe(int*);
int write(int, const void*, int);
int read(int, void*, int);
int close(int);
int kill(int);
int exec(const char*, char**);
int open(const char*, int);
int mknod(const char*, short, short);
int unlink(const char*);
int fstat(int fd, struct stat*);
int link(const char*, const char*);
int mkdir(const char*);
int chdir(const char*);
int dup(int);
int getpid(void);
char* sys_sbrk(int,int);
int pause(int);
int uptime(void);
int power(int, int);
int getpinfo(struct pinfo *arr, int max);
int killtree(int pid);


// ulib.c
int stat(const char*, struct stat*);
char* strcpy(char*, const char*);
void *memmove(void*, const void*, int);
char* strchr(const char*, char c);
int strcmp(const char*, const char*);
char* gets(char*, int max);
uint strlen(const char*);
void* memset(void*, int, uint);
int atoi(const char*);
int memcmp(const void *, const void *, uint);
void *memcpy(void *, const void *, uint);
char* sbrk(int);
char* sbrklazy(int);

// printf.c
void fprintf(int, const char*, ...) __attribute__ ((format (printf, 2, 3)));
void printf(const char*, ...) __attribute__ ((format (printf, 1, 2)));

// umalloc.c
void* malloc(uint);
void free(void*);


// shm.c
int freemem(void);
int pgtbl(int, struct pgtbl_ent*, int);
int mprotect(void*, int, int);
int shmget(int, int, int);
void *shmat(int, void*, ...);   // tolerant of 2 or 3 args; see note 2
int shmdt(void*);
int shmctl(int, int, void*);

// sync.c (HW7)
int semget(int key, int value, int flags);
int semwait(int id);
int sempost(int id);
int semctl(int id, int cmd, void *);  // SEM_STAT takes a struct seminfo*
int baralloc(int n);
int barwait(int id);
int barfree(int id);
int barstat(int id, struct barinfo*);
