// Physical memory allocator, for user processes,
// kernel stacks, page-table pages,
// and pipe buffers. Allocates whole 4096-byte pages.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "defs.h"

void freerange(void *pa_start, void *pa_end);

extern char end[]; // first address after kernel.
                   // defined by kernel.ld.

struct run {
  struct run *next;
};

struct {
  struct spinlock lock;
  struct run *freelist;
} kmem[NCPU];

void
kinit()
{
  for(int i = 0;i < NCPU;i ++)
  {
    initlock(&kmem[i].lock, "kmem");
  }
  freerange(end, (void*)PHYSTOP);
}

void
freerange(void *pa_start, void *pa_end)
{
  char *p;
  p = (char*)PGROUNDUP((uint64)pa_start);
  for(; p + PGSIZE <= (char*)pa_end; p += PGSIZE)
    kfree(p);
}

// Free the page of physical memory pointed at by pa,
// which normally should have been returned by a
// call to kalloc().  (The exception is when
// initializing the allocator; see kinit above.)
void
kfree(void *pa)
{
  struct run *r;

  if(((uint64)pa % PGSIZE) != 0 || (char*)pa < end || (uint64)pa >= PHYSTOP)
    panic("kfree");

  // Fill with junk to catch dangling refs.
  memset(pa, 1, PGSIZE);

  r = (struct run*)pa;

  push_off();
  int id = cpuid();
  pop_off();

  acquire(&kmem[id].lock);
  r->next = kmem[id].freelist;
  kmem[id].freelist = r;
  release(&kmem[id].lock);
}

int
steal(int cpuid)
{
  // 先释放锁, 进行偷窃, 避免发生死锁
  release(&kmem[cpuid].lock);
  #define STEAL_COUNT 5
  int succ = 0;
  struct run *r = 0;
  struct run *stolen = 0;
  for (int i = 0;i < NCPU;i ++)
  {
    if (i == cpuid)
    {
      continue;
    }
    acquire(&kmem[i].lock);
    // 先添加到 stolen, 避免同时持有两把锁
    for (int j = 0;j < STEAL_COUNT; j++)
    {
      // get a free memory page from cpu i
      r = kmem[i].freelist;
      if (r)
      {
        // update freelist of cpu i
        kmem[i].freelist = r->next;
        // insert memory page into cpu id
        r->next = stolen;
        // update memory page in cpu id
        stolen = r;
        succ ++;
      }
      else
      {
        break;
      }
    }
    release(&kmem[i].lock);
  }

  // 重新获得锁, 将偷到的内存分配给该 CPU
  acquire(&kmem[cpuid].lock);

  while(stolen)
  {
    struct run *next = stolen->next;
    stolen->next = kmem[cpuid].freelist;
    kmem[cpuid].freelist = stolen;
    stolen = next;
  }

  return succ;
}

// Allocate one 4096-byte page of physical memory.
// Returns a pointer that the kernel can use.
// Returns 0 if the memory cannot be allocated.
void *
kalloc(void)
{
  struct run *r;
  push_off();
  int id = cpuid();
  pop_off();

  acquire(&kmem[id].lock);
  do{
    r = kmem[id].freelist;
    if (r)
    {
      kmem[id].freelist = r->next;
      break;
    }
  }while(steal(id));
  release(&kmem[id].lock);

  if(r)
    memset((char*)r, 5, PGSIZE); // fill with junk
  return (void*)r;
}
