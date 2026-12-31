/* SPDX-License-Identifier: Apache-2.0 */
#ifndef RK_STM32F103RB_DEVICES_H
#define RK_STM32F103RB_DEVICES_H

#include <ktty.h>
#include <ktimerdevice.h>
#include <kwatchdog.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Optional persistent port contexts. NULL selects the defaults below. */
typedef struct
{
    UINT irqPriority; /* unshifted NVIC priority, default 5 */
} RK_STM32F103_IRQ_CONFIG;

typedef struct
{
    ULONG lsiHz; /* nominal or measured LSI clock, default 40000 Hz */
} RK_STM32F103_IWDG_CONFIG;

/* USART1 uses PA9/PA10 and USART2 uses PA2/PA3 (default pins). */
extern RK_TTY_PORT_OPS const RK_STM32F103_USART1_OPS;
extern RK_TTY_PORT_OPS const RK_STM32F103_USART2_OPS;
extern RK_TIMER_DEVICE_PORT_OPS const RK_STM32F103_TIM2_OPS;
extern RK_WATCHDOG_PORT_OPS const RK_STM32F103_IWDG_OPS;

/* Service the open TTY ports from task context. Each poll transfers
 * at most one byte per direction and port. */
VOID kSTM32F103USARTPoll(VOID);
/* Forward TIM2_IRQHandler here. The handler acknowledges the update before
 * notifying the open timer device. */
VOID kSTM32F103TIM2IRQ(VOID);

/* USART2 shares the ST-LINK console. Keep interrupts masked while using the owner. */
RK_TTY *kSTM32F103USART2Owner(VOID);
/* Optional console hook, invoked with interrupts masked after TTY close. */
VOID kSTM32F103USART2ConsoleResume(VOID);

#ifdef __cplusplus
}
#endif
#endif
