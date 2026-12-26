/* TIM2 drives the deterministic peripheral input fixtures in IRQ context. */
#ifndef INTERACTION_DEMO_TIMER_H
#define INTERACTION_DEMO_TIMER_H
#include <kstm32f103rb_devices.h>
static RK_TIMER_DEVICE demoTimer;
static VOID (*demoTimerHandler)(VOID);

VOID TIM2_IRQHandler(VOID)
{
    kSTM32F103TIM2IRQ();
}

static VOID DemoTimerNotify(RK_DEVICE const *device, ULONG events, VOID *arg)
{
    (void)device;
    (void)events;
    (void)arg;
    if (!demoFinished)
        demoTimerHandler();
}

static inline VOID DemoStartTimer(ULONG periodUs, VOID (*handler)(VOID))
{
    RK_TIMER_DEVICE_CONFIG config = {periodUs, RK_TRUE};
    RK_DEVICE_NOTIFY notify = {DemoTimerNotify, NULL};
    demoTimerHandler = handler;
    DesignPattRequire(kTimerDeviceInit(&demoTimer, &RK_STM32F103_TIM2_OPS, NULL), "TIM2 init");
    DesignPattRequire(kDevOpen(&demoTimer.device, &config), "TIM2 open");
    DesignPattRequire(kDevIoctl(&demoTimer.device, RK_DEV_IOCTL_SET_NOTIFY, &notify), "TIM2 notify");
    DesignPattRequire(kDevIoctl(&demoTimer.device, RK_DEV_IOCTL_START, NULL), "TIM2 start");
}
#endif
