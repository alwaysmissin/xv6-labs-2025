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

// Reference counting for Copy-on-Write (COW).
// Each physical page has a reference count tracking how many
// page table entries point to it. A page is only freed when
// its reference count drops to 0.
struct spinlock reflock;
uint8 ref_count[PHYPG_NR];  // indexed by PHYPG_IDX(pa)

struct {
  struct spinlock lock;
  struct run *freelist;
} kmem;

// Increment reference count for physical page pa (COW sharing).
inline void incref(uint64 pa)
{
  acquire(&reflock);
  ref_count[PHYPG_IDX(pa)] ++;
  release(&reflock);
}

// Decrement reference count for physical page pa.
// Called when a page table entry pointing to pa is removed.
inline void decref(uint64 pa)
{
  acquire(&reflock);
  if (ref_count[PHYPG_IDX(pa)] >= 1)
  {
    ref_count[PHYPG_IDX(pa)] -= 1;
  }
  release(&reflock);
}

// Return the current reference count for physical page pa.
// Used by cow() to check if a page has only one reference
// (in which case it can be made writable in-place without copying).
inline uint8 getref(uint64 pa)
{
  acquire(&reflock);
  uint8 rc = ref_count[PHYPG_IDX(pa)];
  release(&reflock);
  return rc;
}

void
kinit()
{
  initlock(&kmem.lock, "kmem");
  initlock(&reflock, "cow");
  // 初始化引用计数
  memset(ref_count, 0, PHYPG_NR);
  freerange(end, (void*)PHYSTOP);
}

void
freerange(void *pa_start, void *pa_end)
{
  char *p;
  p = (char*)PGROUNDUP((uint64)pa_start);
  for(; p + PGSIZE <= (char*)pa_end; p += PGSIZE)
  {
    ref_count[PHYPG_IDX((uint64)p)] = 1;
    kfree(p);
  }
}

// Free the page of physical memory pointed at by pa,
// which normally should have been returned by a
// call to kalloc().  (The exception is when
// initializing the allocator; see kinit above.)
//
// COW-aware: decrements the reference count instead of freeing
// immediately. The page is only returned to the free list when
// the reference count drops to 0 (no more page table entries
// point to this physical page).
void
kfree(void *pa)
{
  struct run *r;

  if(((uint64)pa % PGSIZE) != 0 || (char*)pa < end || (uint64)pa >= PHYSTOP)
  {
    panic("kfree");
  }
  acquire(&reflock);
  if (ref_count[PHYPG_IDX((uint64)pa)] >= 1)
    ref_count[PHYPG_IDX((uint64)pa)] -= 1;
  int do_free = (ref_count[PHYPG_IDX((uint64)pa)] == 0);
  release(&reflock);

  if (!do_free)
  {
    return;
  }

  // Fill with junk to catch dangling refs.
  memset(pa, 1, PGSIZE);

  r = (struct run*)pa;

  acquire(&kmem.lock);
  r->next = kmem.freelist;
  kmem.freelist = r;
  release(&kmem.lock);
}

// Allocate one 4096-byte page of physical memory.
// Returns a pointer that the kernel can use.
// Returns 0 if the memory cannot be allocated.
// COW-aware: sets initial reference count to 1.
void *
kalloc(void)
{
  struct run *r;

  acquire(&kmem.lock);
  r = kmem.freelist;
  if(r)
  {
    kmem.freelist = r->next;
    acquire(&reflock);
    ref_count[PHYPG_IDX((uint64)r)] = 1;
    release(&reflock);
  }
  release(&kmem.lock);


  if(r)
    memset((char*)r, 5, PGSIZE); // fill with junk
  return (void*)r;
}
