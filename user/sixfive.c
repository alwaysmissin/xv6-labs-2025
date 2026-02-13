#include "kernel/types.h"
#include "user/user.h"
#include "kernel/fcntl.h"

int isdigital(char c)
{
  return c >= '0' && c <= '9';
}

void sixfive(const char *path)
{
  int fd = open(path, O_RDONLY);
  char buf[64];
  char temp;
  char *p = buf;
  while(read(fd, &temp, sizeof(temp)) != 0)
  {
    if (isdigital(temp))
    {
      *p ++ = temp;
    }
    else if (strchr(" -\r\t\n./,", temp))
    {
      *p ++ = 0;
      int num = atoi(buf);
      if (num % 5 == 0 || num % 6 == 0)
        printf("%d\n", num);
      p = buf;
    }
  }
  int num = atoi(buf);
  if (num % 5 == 0 || num % 6 == 0)
    printf("%d\n", num);
  p = buf;
  
  close(fd);
}

int main(int argc, char *argv[])
{
  if (argc < 2)
  {
    fprintf(1, "usage: sixfive <txt-file>\n");
    exit(-1);
  }

  for (int i = 1;i < argc;i ++)
  {
    sixfive(argv[i]);
  }

  return 0;
}