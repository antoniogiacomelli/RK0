/* SPDX-License-Identifier: Apache-2.0 */
/******************************************************************************/
/**                                                                           */
/** RK0 - The Embedded Real-Time Kernel '0'                                   */
/**                                                                           */
/** VERSION: V1.0.0   | www.rkernel0.org                                      */
/**                                                                           */
/** You may obtain a copy of the License at :                                 */
/** http://www.apache.org/licenses/LICENSE-2.0                                */
/**                                                                           */
/******************************************************************************/

/******************************************************************************/
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/times.h>
#include <unistd.h>
#include <errno.h>
#include <kcommondefs.h>

/* INFO: The below back end syscalls are a copy from the STM32CubeMX auto
generated sys calls */

char *__env[1] = {0};
char **environ = __env;

/* The ARM linker exports flat addresses and an absolute stack size.
 * Keep the break as an offset from _end, including the one-past limit. */
static UINTPTR heapUsed;

void *_sbrk(ptrdiff_t incr)
{
    extern BYTE _end;
    extern BYTE _estack;
    extern BYTE _Min_Stack_Size;
    UINTPTR const base = (UINTPTR)&_end;
    UINTPTR const top = (UINTPTR)&_estack;
    UINTPTR const reserved = (UINTPTR)&_Min_Stack_Size;

    if ((top < base) || (reserved > top - base))
    {
        errno = ENOMEM;
        return (void *)-1;
    }

    UINTPTR const capacity = top - base - reserved;
    UINTPTR const previous = base + heapUsed;
    if (incr < 0)
    {
        /* Avoid negating PTRDIFF_MIN in the signed type. */
        UINTPTR const amount = (UINTPTR)(-(incr + 1)) + 1UL;
        if (amount > heapUsed)
        {
            errno = ENOMEM;
            return (void *)-1;
        }
        heapUsed -= amount;
    }
    else
    {
        UINTPTR const amount = (UINTPTR)incr;
        if (amount > capacity - heapUsed)
        {
            errno = ENOMEM;
            return (void *)-1;
        }
        heapUsed += amount;
    }

    return (void *)previous;
}

extern int __io_putchar(int ch) __attribute__((weak));
extern int __io_getchar(void) __attribute__((weak));

int _gettid(void)
{
    return 1;
}

int _kill(int tid, int sig)
{
    (void)tid;
    (void)sig;
    errno = EINVAL;
    return -1;
}

void _exit(int status)
{
    _kill(status, -1);
    while (1)
    {
    } /* Make sure we hang here */
}

__attribute__((weak)) int _read(int file, char *ptr, int len)
{
    (void)file;
    int DataIdx;

    for (DataIdx = 0; DataIdx < len; DataIdx++)
    {
        *ptr++ = __io_getchar();
    }

    return len;
}

__attribute__((weak)) int _write(int file, char const *ptr, int len)
{
    (void)file;
    int DataIdx;

    for (DataIdx = 0; DataIdx < len; DataIdx++)
    {
        __io_putchar(*ptr++);
    }
    return len;
}

int _close(int file)
{
    (void)file;
    return -1;
}

int _fstat(int file, struct stat *st)
{
    (void)file;
    st->st_mode = S_IFCHR;
    return 0;
}

int _isatty(int file)
{
    (void)file;
    return 1;
}

int _lseek(int file, int ptr, int dir)
{
    (void)file;
    (void)ptr;
    (void)dir;
    return 0;
}

int _open(char *path, int flags, ...)
{
    (void)path;
    (void)flags;
    /* Pretend like we always fail */
    return -1;
}

int _wait(int *status)
{
    (void)status;
    errno = ECHILD;
    return -1;
}

int _unlink(char *name)
{
    (void)name;
    errno = ENOENT;
    return -1;
}

int _times(struct tms *buf)
{
    (void)buf;
    return -1;
}

int _stat(char *file, struct stat *st)
{
    (void)file;
    st->st_mode = S_IFCHR;
    return 0;
}

int _link(char *old, char *new)
{
    (void)old;
    (void)new;
    errno = EMLINK;
    return -1;
}

int _fork(void)
{
    errno = EAGAIN;
    return -1;
}

int _execve(char *name, char **argv, char **env)
{
    (void)name;
    (void)argv;
    (void)env;
    errno = ENOMEM;
    return -1;
}
