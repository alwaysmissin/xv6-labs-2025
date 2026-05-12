// Mutual exclusion lock.
struct spinlock {
  uint locked;       // Is the lock held?

  // For debugging:
  char *name;        // Name of lock.
  struct cpu *cpu;   // The cpu holding the lock.
#ifdef LAB_LOCK
  int nts;
  int n;
#endif
};

#ifdef LAB_LOCK
typedef enum {
  WRITER_IDLE,
  WRITER_WAITING,
  WRITER_WRITING,
} writer_state_t;
// Reader-writer lock.
struct rwspinlock {
  // Replace this with your implementation.
  struct spinlock l;
  int reader_count;
  writer_state_t writer_state;
};
#endif
