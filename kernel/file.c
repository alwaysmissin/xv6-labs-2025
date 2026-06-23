//
// Support functions for system calls that involve file descriptors.
//

#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "fs.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "file.h"
#include "stat.h"
#include "proc.h"
#include "fcntl.h"

struct devsw devsw[NDEV];
struct {
  struct spinlock lock;
  struct file file[NFILE];
} ftable;

void
fileinit(void)
{
  initlock(&ftable.lock, "ftable");
}

// Allocate a file structure.
struct file*
filealloc(void)
{
  struct file *f;

  acquire(&ftable.lock);
  for(f = ftable.file; f < ftable.file + NFILE; f++){
    if(f->ref == 0){
      f->ref = 1;
      release(&ftable.lock);
      return f;
    }
  }
  release(&ftable.lock);
  return 0;
}

// Increment ref count for file f.
struct file*
filedup(struct file *f)
{
  acquire(&ftable.lock);
  if(f->ref < 1)
    panic("filedup");
  f->ref++;
  release(&ftable.lock);
  return f;
}

// Close file f.  (Decrement ref count, close when reaches 0.)
void
fileclose(struct file *f)
{
  struct file ff;

  acquire(&ftable.lock);
  if(f->ref < 1)
    panic("fileclose");
  if(--f->ref > 0){
    release(&ftable.lock);
    return;
  }
  ff = *f;
  f->ref = 0;
  f->type = FD_NONE;
  release(&ftable.lock);

  if(ff.type == FD_PIPE){
    pipeclose(ff.pipe, ff.writable);
  } else if(ff.type == FD_INODE || ff.type == FD_DEVICE){
    begin_op();
    iput(ff.ip);
    end_op();
  }
}

// Get metadata about file f.
// addr is a user virtual address, pointing to a struct stat.
int
filestat(struct file *f, uint64 addr)
{
  struct proc *p = myproc();
  struct stat st;
  
  if(f->type == FD_INODE || f->type == FD_DEVICE){
    ilock(f->ip);
    stati(f->ip, &st);
    iunlock(f->ip);
    if(copyout(p->pagetable, addr, (char *)&st, sizeof(st)) < 0)
      return -1;
    return 0;
  }
  return -1;
}

// Read from file f.
// addr is a user virtual address.
int
fileread(struct file *f, uint64 addr, int n)
{
  int r = 0;

  if(f->readable == 0)
    return -1;

  if(f->type == FD_PIPE){
    r = piperead(f->pipe, addr, n);
  } else if(f->type == FD_DEVICE){
    if(f->major < 0 || f->major >= NDEV || !devsw[f->major].read)
      return -1;
    r = devsw[f->major].read(1, addr, n);
  } else if(f->type == FD_INODE){
    ilock(f->ip);
    if((r = readi(f->ip, 1, addr, f->off, n)) > 0)
      f->off += r;
    iunlock(f->ip);
  } else {
    panic("fileread");
  }

  return r;
}

// Write to file f.
// addr is a user virtual address.
int
filewrite(struct file *f, uint64 addr, int n)
{
  int r, ret = 0;

  if(f->writable == 0)
    return -1;

  if(f->type == FD_PIPE){
    ret = pipewrite(f->pipe, addr, n);
  } else if(f->type == FD_DEVICE){
    if(f->major < 0 || f->major >= NDEV || !devsw[f->major].write)
      return -1;
    ret = devsw[f->major].write(1, addr, n);
  } else if(f->type == FD_INODE){
    // write a few blocks at a time to avoid exceeding
    // the maximum log transaction size, including
    // i-node, indirect block, allocation blocks,
    // and 2 blocks of slop for non-aligned writes.
    int max = ((MAXOPBLOCKS-1-1-2) / 2) * BSIZE;
    int i = 0;
    while(i < n){
      int n1 = n - i;
      if(n1 > max)
        n1 = max;

      begin_op();
      ilock(f->ip);
      if ((r = writei(f->ip, 1, addr + i, f->off, n1)) > 0)
        f->off += r;
      iunlock(f->ip);
      end_op();

      if(r != n1){
        // error from writei
        break;
      }
      i += r;
    }
    ret = (i == n ? n : -1);
  } else {
    panic("filewrite");
  }

  return ret;
}

int kmunmap(uint64 addr, size_t len)
{
  struct proc *p = myproc();

  if (len <= 0)
    return -1;

  struct vma *pvma;
  for (int i = 0; i < MAXVMA; i ++)
  {
    pvma = &p->vmas[i];
    if (pvma->used && addr >= pvma->addr && addr + len <= pvma->addr + pvma->len)
    {
      break;
    }
    pvma = 0;
  }

  if (!pvma)
  {
    return -1;
  }

  struct file *pfile = pvma->file;
  uint64 va = PGROUNDDOWN(addr);
  uint64 sz = PGROUNDUP(len);
  // do write back
  if (pvma->flags & MAP_SHARED && pvma->prot & PROT_WRITE)
  {
    struct inode *ip = pfile->ip;
    // File size is stable across this loop: we never write past it.
    ilock(ip);
    uint64 fsize = ip->size;
    iunlock(ip);
    // Persist only already-faulted pages. A page that was never accessed
    // has no modifications to write, and faulting it here would recurse
    // into vmfault -> ilock(ip) while filewrite already holds ip->lock,
    // deadlocking. Cap each page at fsize so we never extend the file.
    for (uint64 a = va; a < va + sz; a += PGSIZE) {
      pte_t *pte = walk(p->pagetable, a, 0);
      if (pte == 0 || (*pte & PTE_V) == 0)
        continue;
      uint64 fileoff = pvma->offset + (a - pvma->addr);
      if (fileoff >= fsize)
        continue;
      uint64 n = (fileoff + PGSIZE > fsize) ? (fsize - fileoff) : PGSIZE;
      pfile->off = fileoff;
      filewrite(pfile, a, n);
    }
  }
  // unmap it 
  uvmunmap(p->pagetable, va, sz / PGSIZE, 1);

  // adjust the vma
  if (addr == pvma->addr)
  {
    if (len == pvma->len)
    {
      pvma->used = 0;
      fileclose(pvma->file);
    }
    else
    {
      pvma->unmaped = 1;
      pvma->addr += len;
      pvma->offset += len;
      pvma->len -= len;
    }
  }
  else if (addr + len == pvma->addr + pvma->len)
  {
    pvma->unmaped = 1;
    pvma->len -= len;
  }
  else
  {
    return -1;
  }


  return 0;

}

