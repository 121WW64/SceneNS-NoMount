#define _GNU_SOURCE
#include <sched.h>
#include <sys/mount.h>
#include <unistd.h>

int main(void)
{
    if (unshare(CLONE_NEWNS) != 0)
        return 1;
    if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) != 0)
        return 1;
    execl("/system/bin/sh", "sh", (char *)0);
    return 1;
}
