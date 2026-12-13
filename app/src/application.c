/* SPDX-License-Identifier: Apache-2.0 */
#include <kapi.h>
#include <qemu_uart.h>

#define STACK_WORDS 128U

RK_DECLARE_TASK(helloHandle, HelloTask, helloStack, STACK_WORDS)

VOID HelloTask(VOID *args)
{
    RK_UNUSEARGS
    while (1)
    {
        kPuts("Hello from RK0!\r\n");
        kSleep(RK_MS_TO_TICKS(1000UL));
    }
}

VOID kApplicationInit(VOID)
{
    kTaskInit(&helloHandle, HelloTask, RK_NO_ARGS, "Hello",
              helloStack, STACK_WORDS, 3U, RK_PREEMPT);
}

int main(VOID)
{
    kCoreInit();
    kInit();
    return (0);
}
