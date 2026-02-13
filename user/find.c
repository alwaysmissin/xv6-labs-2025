#include "kernel/types.h"
#include "kernel/fs.h"
#include "kernel/fcntl.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/param.h"

char *simple_name(const char *path)
{
  char *p;
  for (p = ((char*)path) + strlen(path); p >= path && *p != '/'; p--)
  {
  }
  p++;
  return p;
}

void find(const char *path, const char *name, int do_execute, int exe_argc, char *execute[MAXARG])
{
  int fd = open(path, O_RDONLY);
  if (fd < 0)
  {
    fprintf(2, "find: cannot open %s\n", path);
    return;
  }
  struct stat st;
  if (0 == fstat(fd, &st))
  {
    switch(st.type)
    {
      case T_DEVICE:
      case T_FILE:
      {
        if (strcmp(simple_name(path), name) == 0)
        {
          if (do_execute)
          {
            int pid = fork();
            if (pid == 0)
            {
              execute[exe_argc] = (char*)path;
              execute[exe_argc + 1] = 0;
              exec(execute[0], execute);
              fprintf(2, "find: exec %s failed\n", execute[0]);
              exit(1);
            }
            else
            {
              wait(0);
            }
          }
          else
          {
            printf("%s\n", path);
          }
        }
        break;
      }
      case T_DIR:
      {
        char buf[256];
        char *p;
        struct dirent de;
        if (strlen(path) + 1 + DIRSIZ + 1 > sizeof(buf))
        {
          printf("find: path too long\n");
          break;
        }
        strcpy(buf, path);
        p = buf + strlen(buf);
        *p = '/';
        p++;
        while(read(fd, &de, sizeof(de)) == sizeof(de))
        {
          if (de.inum == 0)
            continue;
          memmove(p, de.name, DIRSIZ);
          p[DIRSIZ] = 0;
          // printf("p: %s\n", p);
          if (strcmp(p, ".") != 0 && strcmp(p, "..") != 0)
          {
            find(buf, name, do_execute, exe_argc, execute);
          }
          else 
          {
            continue;
          }
        }
        break;
      }
    }
  }
  close(fd);
}

int main(int argc, char *argv[])
{
  if (argc < 3)
  {
    fprintf(2, "usage: find <dir> <name>\n");
    exit(-1);
  }
  char *dir = argv[1];
  char *name = argv[2];
  char *execute[MAXARG];

  int do_execute = 0;
  int exe_argc = 0;
  if (argc >= 5 && strcmp(argv[3], "-exec") == 0)
  {
    do_execute = 1;
    for (int i = 4; i < argc; i ++, exe_argc ++)
    {
      execute[exe_argc] = argv[i];
    }
    if (exe_argc > MAXARG)
    {
      fprintf(2, "err: too many arguments\n");
      exit(1);
    }
  }

  find(dir, name, do_execute, exe_argc, execute);

  return 0;
}