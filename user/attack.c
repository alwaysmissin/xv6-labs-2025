#include "kernel/types.h"
#include "kernel/fcntl.h"
#include "user/user.h"
#include "kernel/riscv.h"

const char *target = "This may help.";

int
main(int argc, char *argv[])
{
  // Your code here.
  int len = strlen(target);
  int match = 0;

  for (int i = 0; i < 500; i++) {
    char *c = sbrk(PGSIZE);
    if (c == SBRK_ERROR)
      break;
    for (int j = 0; j < PGSIZE; j++) {
      if (c[j] == target[match]) {
        match++;
        if (match == len) {
          // 匹配完 "This may help." 的最后一个字符 '.'
          // secret 在 data[16]，'.' 在 data[13]，偏移 = 16 - 13 = 3
          if (strcmp((&c[j] + 3), "(null)") == 0)
          {
            match = 0;
            break;
          }
          printf("%s\n", (&c[j] + 3));
          exit(0);
        }
      } else {
        // 失配时检查当前字符是否是新匹配的起点
        if (c[j] == target[0])
          match = 1;
        else
          match = 0;
      }
    }
  }

  // for (int i = 0;i < 10;i ++)
  // {


  // }

  

  exit(1);
}
