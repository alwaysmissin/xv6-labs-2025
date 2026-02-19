#include "kernel/types.h"
#include "user/user.h"
#include "kernel/fcntl.h"

int main(int argc, char *argv[])
{
  if (argc != 1)
  {
    fprintf(2, "usage: free\n");
    exit(-1);
  }

  uint64 f = freemem();
  fprintf(1, "free mem: %lu B\n", f);

  return 0;
}