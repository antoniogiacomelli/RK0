/* SPDX-License-Identifier: Apache-2.0 */
/******************************************************************************/
/**                                                                           */
/** RK0 - The Embedded Real-Time Kernel '0'                                   */
/**                                                                           */
/** VERSION: V0.95.0  | www.rkernel0.org                                      */
/**                                                                           */
/** You may obtain a copy of the License at :                                 */
/** http://www.apache.org/licenses/LICENSE-2.0                                */
/**                                                                           */
/******************************************************************************/


#include <qemu_uart.h>
#include <kapi.h>
#include <ktrace.h>

#if defined(STM32F103xB) || defined(RK_MCU_F103RB)
#include <kstm32f103rb_devices.h>
#endif
#if defined(STM32F401xE) || defined(RK_MCU_F401RE)
#include <kf401re.h>
#endif
#if defined(STM32F030x8) || defined(RK_MCU_F030R8)
#include <kf030r8.h>
#endif
/*
This file implements a simple put char (extended to put string) and use it
on the _write backend syscall so printf can be used.
For QEMU machines LM3S6965EVB (Texas Cortex M3) and
MICROBIT (BBC Cortex-M0), and for the supported STM32 USART2 consoles.
*/

#if (defined(STM32F103xB) || defined(RK_MCU_F103RB) ||                        \
     ((RK_CONF_TRACE == ON) &&                                                \
      (defined(QEMU_MACHINE_LM3S6965EVB) || defined(QEMU_MACHINE_MICROBIT))))
#define NVIC_ISER ((volatile unsigned long *)0xE000E100UL)
#define NVIC_ICPR ((volatile unsigned long *)0xE000E280UL)

static void uartNvicEnable_(unsigned const irqNum)
{
    unsigned const bank = irqNum / 32U;
    unsigned long const mask = 1UL << (irqNum % 32U);
    NVIC_ICPR[bank] = mask;
    NVIC_ISER[bank] = mask;
}
#endif

#if ((RK_CONF_TRACE == ON) &&                                                \
     (defined(QEMU_MACHINE_LM3S6965EVB) || defined(QEMU_MACHINE_MICROBIT) ||  \
      defined(STM32F103xB) || defined(RK_MCU_F103RB)))
#if defined(QEMU_MACHINE_MICROBIT)
#define TRACE_UART_RX_BUF_SIZE 32U
#else
#define TRACE_UART_RX_BUF_SIZE 64U
#endif
#define TRACE_UART_RX_BUF_MASK (TRACE_UART_RX_BUF_SIZE - 1U)

static volatile unsigned traceUartRxHead;
static volatile unsigned traceUartRxTail;
static char traceUartRxBuf[TRACE_UART_RX_BUF_SIZE];

static void traceUartRxPush_(char const ch)
{
    unsigned const head = traceUartRxHead;
    unsigned const next = (head + 1U) & TRACE_UART_RX_BUF_MASK;

    if (next != traceUartRxTail)
    {
        traceUartRxBuf[head] = ch;
        traceUartRxHead = next;
    }
}

static int traceUartRxPop_(char *const chPtr)
{
    int ret = 0;
    RK_CR_AREA
    RK_CR_ENTER

    if (traceUartRxTail != traceUartRxHead)
    {
        unsigned const tail = traceUartRxTail;
        *chPtr = traceUartRxBuf[tail];
        traceUartRxTail = (tail + 1U) & TRACE_UART_RX_BUF_MASK;
        ret = 1;
    }

    RK_CR_EXIT
    return (ret);
}
#endif

#if defined(QEMU_MACHINE_MICROBIT)

static void uart_init_once(void)
{
    static unsigned char init_done;
    if (init_done)
        return;

    UART_TASKS_STOPRX = 1;
    UART_PSELRXD = MICROBIT_RX_PIN;
    UART_PSELTXD = MICROBIT_TX_PIN;
    UART_BAUDRATE = UART_BAUD_115200;
    UART_CONFIG = 0;
    UART_ENABLE = UART_ENABLE_TXRX;

    UART_EVENTS_RXDRDY = 0;
    UART_EVENTS_TXDRDY = 0;
    UART_TASKS_STARTRX = 1;
    init_done = 1;
}
#endif

#if defined(STM32F103xB) || defined(RK_MCU_F103RB)
#define STM32F103_USART2_BASE (0x40004400UL)
#define STM32F103_USART2_SR                                                  \
    (*(volatile unsigned long *)(STM32F103_USART2_BASE + 0x00UL))
#define STM32F103_USART2_DR                                                  \
    (*(volatile unsigned long *)(STM32F103_USART2_BASE + 0x04UL))
#define STM32F103_USART2_BRR                                                 \
    (*(volatile unsigned long *)(STM32F103_USART2_BASE + 0x08UL))
#define STM32F103_USART2_CR1                                                 \
    (*(volatile unsigned long *)(STM32F103_USART2_BASE + 0x0CUL))
#define STM32F103_USART2_CR2                                                 \
    (*(volatile unsigned long *)(STM32F103_USART2_BASE + 0x10UL))
#define STM32F103_USART2_CR3                                                 \
    (*(volatile unsigned long *)(STM32F103_USART2_BASE + 0x14UL))
#define STM32F103_USART_SR_ORE (1UL << 3)
#define STM32F103_USART_SR_RXNE (1UL << 5)
#define STM32F103_USART_SR_TXE (1UL << 7)
#define STM32F103_USART_CR1_RE (1UL << 2)
#define STM32F103_USART_CR1_TE (1UL << 3)
#define STM32F103_USART_CR1_RXNEIE (1UL << 5)
#define STM32F103_USART_CR1_UE (1UL << 13)
#define STM32F103_USART2_BAUD (115200UL)
#define STM32F103_USART2_IRQN 38U

#define STM32F103_RCC_BASE (0x40021000UL)
#define STM32F103_RCC_CFGR                                                   \
    (*(volatile unsigned long *)(STM32F103_RCC_BASE + 0x04UL))
#define STM32F103_RCC_APB2ENR                                                \
    (*(volatile unsigned long *)(STM32F103_RCC_BASE + 0x18UL))
#define STM32F103_RCC_APB1RSTR                                               \
    (*(volatile unsigned long *)(STM32F103_RCC_BASE + 0x10UL))
#define STM32F103_RCC_APB1ENR                                                \
    (*(volatile unsigned long *)(STM32F103_RCC_BASE + 0x1CUL))
#define STM32F103_RCC_APB2ENR_AFIOEN (1UL << 0)
#define STM32F103_RCC_APB2ENR_IOPAEN (1UL << 2)
#define STM32F103_RCC_APB1RSTR_USART2RST (1UL << 17)
#define STM32F103_RCC_APB1ENR_USART2EN (1UL << 17)
#define STM32F103_RCC_CFGR_SWS_MASK (3UL << 2U)
#define STM32F103_RCC_CFGR_SWS_HSI (0UL << 2U)
#define STM32F103_RCC_CFGR_SWS_HSE (1UL << 2U)
#define STM32F103_RCC_CFGR_SWS_PLL (2UL << 2U)
#define STM32F103_RCC_CFGR_PPRE1_MASK (7UL << 8U)
#define STM32F103_RCC_CFGR_PPRE1_SHIFT (8U)
#define STM32F103_RCC_CFGR_PLLSRC_HSE (1UL << 16U)
#define STM32F103_RCC_CFGR_PLLXTPRE (1UL << 17U)
#define STM32F103_RCC_CFGR_PLLMUL_MASK (0xFUL << 18U)
#define STM32F103_RCC_CFGR_PLLMUL_SHIFT (18U)

#define STM32F103_GPIOA_BASE (0x40010800UL)
#define STM32F103_GPIOA_CRL                                                  \
    (*(volatile unsigned long *)(STM32F103_GPIOA_BASE + 0x00UL))
#define STM32F103_GPIOA_ODR                                                  \
    (*(volatile unsigned long *)(STM32F103_GPIOA_BASE + 0x0CUL))

#define STM32F103_HSI_HZ (8000000UL)

#ifndef RK_CONF_STM32F103_HSECLK
#define RK_CONF_STM32F103_HSECLK (8000000UL)
#endif

static unsigned long stm32f103rb_apb_div_(unsigned long prescalerBits)
{
    unsigned long const prescaler = prescalerBits >> STM32F103_RCC_CFGR_PPRE1_SHIFT;

    if (prescaler < 4UL)
    {
        return 1UL;
    }

    return 1UL << (prescaler - 3UL);
}

static unsigned long stm32f103rb_sysclk_hz_(void)
{
    unsigned long const cfgr = STM32F103_RCC_CFGR;
    unsigned long sysclk = STM32F103_HSI_HZ;

    if ((cfgr & STM32F103_RCC_CFGR_SWS_MASK) == STM32F103_RCC_CFGR_SWS_HSE)
    {
        sysclk = RK_CONF_STM32F103_HSECLK;
    }
    else if ((cfgr & STM32F103_RCC_CFGR_SWS_MASK) ==
             STM32F103_RCC_CFGR_SWS_PLL)
    {
        unsigned long pllInput = STM32F103_HSI_HZ / 2UL;
        unsigned long pllMul = ((cfgr & STM32F103_RCC_CFGR_PLLMUL_MASK) >>
                                STM32F103_RCC_CFGR_PLLMUL_SHIFT) +
                               2UL;

        if ((cfgr & STM32F103_RCC_CFGR_PLLSRC_HSE) != 0UL)
        {
            pllInput = RK_CONF_STM32F103_HSECLK;
            if ((cfgr & STM32F103_RCC_CFGR_PLLXTPRE) != 0UL)
            {
                pllInput /= 2UL;
            }
        }

        if (pllMul > 16UL)
        {
            pllMul = 16UL;
        }

        sysclk = pllInput * pllMul;
    }

    return sysclk;
}

static unsigned long stm32f103rb_usart2clk_hz_(void)
{
    unsigned long const ppre1Bits = STM32F103_RCC_CFGR &
                                    STM32F103_RCC_CFGR_PPRE1_MASK;

    return stm32f103rb_sysclk_hz_() / stm32f103rb_apb_div_(ppre1Bits);
}

static unsigned char stm32f103rbUartInitialised;

static void stm32f103rb_uart_init_once(void)
{
    volatile unsigned long fence;
    unsigned long usartClk;

    if (stm32f103rbUartInitialised)
    {
        return;
    }

    usartClk = stm32f103rb_usart2clk_hz_();

    STM32F103_RCC_APB2ENR |= STM32F103_RCC_APB2ENR_AFIOEN |
                             STM32F103_RCC_APB2ENR_IOPAEN;
    STM32F103_RCC_APB1ENR |= STM32F103_RCC_APB1ENR_USART2EN;
    fence = STM32F103_RCC_APB2ENR;
    fence = STM32F103_RCC_APB1ENR;
    (void)fence;

    STM32F103_RCC_APB1RSTR |= STM32F103_RCC_APB1RSTR_USART2RST;
    STM32F103_RCC_APB1RSTR &= ~STM32F103_RCC_APB1RSTR_USART2RST;

    /* NUCLEO-F103RB exposes USART2 on PA2/PA3 through the ST-LINK VCP. */
    STM32F103_GPIOA_CRL &= ~((0xFUL << (2U * 4U)) |
                             (0xFUL << (3U * 4U)));
    STM32F103_GPIOA_CRL |= ((0xBUL << (2U * 4U)) |
                            (0x4UL << (3U * 4U)));
    STM32F103_GPIOA_ODR |= (1UL << 3U);

    STM32F103_USART2_CR1 = 0UL;
    STM32F103_USART2_CR2 = 0UL;
    STM32F103_USART2_CR3 = 0UL;
    STM32F103_USART2_BRR =
        (usartClk + (STM32F103_USART2_BAUD / 2UL)) /
        STM32F103_USART2_BAUD;
    STM32F103_USART2_CR1 = STM32F103_USART_CR1_UE |
                           STM32F103_USART_CR1_TE |
                           STM32F103_USART_CR1_RE;
    stm32f103rbUartInitialised = 1U;
}

static void (*volatile usart2Receive)(char);

void kUartRxEnable(void (*receive)(char))
{
    RK_CR_AREA
    RK_CR_ENTER
    usart2Receive = receive;
    if (kSTM32F103USART2Owner() == NULL)
    {
        stm32f103rb_uart_init_once();
        STM32F103_USART2_CR1 |= STM32F103_USART_CR1_RXNEIE;
        uartNvicEnable_(STM32F103_USART2_IRQN);
    }
    RK_CR_EXIT
}

void kSTM32F103USART2ConsoleResume(void)
{
    if (stm32f103rbUartInitialised || (usart2Receive != NULL))
    {
        stm32f103rbUartInitialised = 0U;
        stm32f103rb_uart_init_once();
        if (usart2Receive != NULL)
        {
            STM32F103_USART2_CR1 |= STM32F103_USART_CR1_RXNEIE;
            uartNvicEnable_(STM32F103_USART2_IRQN);
        }
    }
}

void USART2_IRQHandler(void)
{
    if (kSTM32F103USART2IRQ())
        return;
    unsigned long const status = STM32F103_USART2_SR;
    if ((status & (STM32F103_USART_SR_RXNE | STM32F103_USART_SR_ORE)) != 0UL)
    {
        /* The status read followed by a data read clears an overrun. */
        char const ch = (char)(STM32F103_USART2_DR & 0xFFUL);
        void (*const receive)(char) = usart2Receive;
        if ((status & STM32F103_USART_SR_RXNE) != 0UL && receive != NULL)
            receive(ch);
    }
}

#endif

#if defined(STM32F030x8) || defined(RK_MCU_F030R8)
static void stm32f030r8_uart_init_once(void)
{
    static unsigned char init_done;
    volatile unsigned long fence;

    if (init_done)
    {
        return;
    }

    K_F030R8_RCC_AHBENR |= K_F030R8_RCC_AHBENR_GPIOAEN;
    K_F030R8_RCC_APB1ENR |= K_F030R8_RCC_APB1ENR_USART2EN;
    fence = K_F030R8_RCC_AHBENR;
    fence = K_F030R8_RCC_APB1ENR;
    (void)fence;

    /* NUCLEO-F030R8 exposes USART2 AF1 on PA2/PA3 through ST-LINK VCP. */
    K_F030R8_GPIOA_MODER &=
        ~((3UL << (2U * 2U)) | (3UL << (3U * 2U)));
    K_F030R8_GPIOA_MODER |=
        (2UL << (2U * 2U)) | (2UL << (3U * 2U));
    K_F030R8_GPIOA_OTYPER &= ~((1UL << 2U) | (1UL << 3U));
    K_F030R8_GPIOA_OSPEEDR |=
        (3UL << (2U * 2U)) | (3UL << (3U * 2U));
    K_F030R8_GPIOA_PUPDR &=
        ~((3UL << (2U * 2U)) | (3UL << (3U * 2U)));
    K_F030R8_GPIOA_PUPDR |= (1UL << (3U * 2U));
    K_F030R8_GPIOA_AFRL &=
        ~((0xFUL << (2U * 4U)) | (0xFUL << (3U * 4U)));
    K_F030R8_GPIOA_AFRL |=
        (1UL << (2U * 4U)) | (1UL << (3U * 4U));

    K_F030R8_USART2_CR1 = 0UL;
    K_F030R8_USART2_BRR =
        (RK_gSysCoreClock + (K_F030R8_USART2_BAUD / 2UL)) /
        K_F030R8_USART2_BAUD;
    K_F030R8_USART2_CR1 = K_F030R8_USART_CR1_UE |
                           K_F030R8_USART_CR1_TE |
                           K_F030R8_USART_CR1_RE;
    init_done = 1U;
}
#endif

#if defined(STM32F401xE) || defined(RK_MCU_F401RE)
static unsigned long stm32f401re_apb1_divisor_(void)
{
    switch ((K_F401RE_RCC_CFGR & K_F401RE_RCC_CFGR_PPRE1_MASK) >>
            K_F401RE_RCC_CFGR_PPRE1_SHIFT)
    {
        case 4UL:
            return (2UL);
        case 5UL:
            return (4UL);
        case 6UL:
            return (8UL);
        case 7UL:
            return (16UL);
        default:
            return (1UL);
    }
}

static unsigned long stm32f401re_usart2clk_hz_(void)
{
    unsigned long coreClock = RK_gSysCoreClock;

    if (coreClock == 0UL)
    {
        coreClock = K_F401RE_SYSCLK_HZ;
    }

    return (coreClock / stm32f401re_apb1_divisor_());
}

static void stm32f401re_uart_init_once(void)
{
    static unsigned char init_done;
    volatile unsigned long fence;
    unsigned long const usartClk = stm32f401re_usart2clk_hz_();

    if (init_done)
    {
        return;
    }

    K_F401RE_RCC_AHB1ENR |= K_F401RE_RCC_AHB1ENR_GPIOAEN;
    K_F401RE_RCC_APB1ENR |= K_F401RE_RCC_APB1ENR_USART2EN;
    fence = K_F401RE_RCC_AHB1ENR;
    fence = K_F401RE_RCC_APB1ENR;
    (void)fence;

    /* NUCLEO-F401RE exposes USART2 on PA2/PA3 through the ST-LINK VCP. */
    K_F401RE_GPIOA_MODER &= ~((3UL << (2U * 2U)) |
                              (3UL << (3U * 2U)));
    K_F401RE_GPIOA_MODER |= ((2UL << (2U * 2U)) |
                             (2UL << (3U * 2U)));
    K_F401RE_GPIOA_OTYPER &= ~((1UL << 2U) | (1UL << 3U));
    K_F401RE_GPIOA_OSPEEDR |= ((2UL << (2U * 2U)) |
                               (2UL << (3U * 2U)));
    K_F401RE_GPIOA_PUPDR &= ~((3UL << (2U * 2U)) |
                              (3UL << (3U * 2U)));
    K_F401RE_GPIOA_PUPDR |= (1UL << (3U * 2U));
    K_F401RE_GPIOA_AFRL &= ~((0xFUL << (2U * 4U)) |
                             (0xFUL << (3U * 4U)));
    K_F401RE_GPIOA_AFRL |= ((7UL << (2U * 4U)) |
                            (7UL << (3U * 4U)));

    K_F401RE_USART2_CR1 = 0UL;
    K_F401RE_USART2_BRR =
        (usartClk + (K_F401RE_USART2_BAUD / 2UL)) /
        K_F401RE_USART2_BAUD;
    K_F401RE_USART2_CR1 = K_F401RE_USART2_CR1_UE |
                          K_F401RE_USART2_CR1_TE |
                          K_F401RE_USART2_CR1_RE;
    init_done = 1U;
}
#endif

#if defined(QEMU_MACHINE_LM3S6965EVB)
void kPutc(char const c)
{
    while (UART0_FR & UART0_FR_TXFF)
        ;
    UART0_DR = c;
}
#elif defined(QEMU_MACHINE_MICROBIT)
void kPutc(char const c)
{
    uart_init_once();
    UART_TASKS_STARTTX = 1;
    UART_TXD = (unsigned long)c;
    while (UART_EVENTS_TXDRDY == 0)
        ;
    UART_EVENTS_TXDRDY = 0;
    UART_TASKS_STOPTX = 1;
}
#elif defined(STM32F103xB) || defined(RK_MCU_F103RB)
void kPutc(char const c)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_TTY const *const ttyPtr = kSTM32F103USART2Owner();
    if (ttyPtr != NULL)
    {
        /* Legacy single-character output is best effort during TTY ownership. */
        kDevWrite(&ttyPtr->device, &c, 1UL);
    }
    else
    {
        stm32f103rb_uart_init_once();
        while ((STM32F103_USART2_SR & STM32F103_USART_SR_TXE) == 0UL)
            ;
        STM32F103_USART2_DR = (unsigned long)((unsigned char)c);
    }
    RK_CR_EXIT
}
#elif defined(STM32F401xE) || defined(RK_MCU_F401RE)
void kPutc(char const c)
{
    stm32f401re_uart_init_once();
    while ((K_F401RE_USART2_SR & K_F401RE_USART2_SR_TXE) == 0UL)
        ;
    K_F401RE_USART2_DR = (unsigned long)((unsigned char)c);
}
#elif defined(STM32F030x8) || defined(RK_MCU_F030R8)
void kPutc(char const c)
{
    stm32f030r8_uart_init_once();
    while ((K_F030R8_USART2_ISR & K_F030R8_USART_ISR_TXE) == 0UL)
        ;
    K_F030R8_USART2_TDR = (unsigned long)((unsigned char)c);
}
#else
void kPutc(char const c) { (void)c; }
#endif

#if (RK_CONF_TRACE == ON)
#if defined(QEMU_MACHINE_LM3S6965EVB)
int kTraceUartGetc(char *chPtr)
{
    if (chPtr == 0)
    {
        return (0);
    }

    if (traceUartRxPop_(chPtr) != 0)
    {
        return (1);
    }

    if (UART0_FR & UART0_FR_RXFE)
    {
        return (0);
    }

    *chPtr = (char)(UART0_DR & 0xFFU);
    return (1);
}

void kTraceUartRxEnable(void)
{
    UART0_ICR = UART0_RXIC | UART0_RTIC;
    UART0_IMSC |= UART0_RXIM | UART0_RTIM;
    uartNvicEnable_(UART0_IRQN);
}

void UART0_Handler(void)
{
    while ((UART0_FR & UART0_FR_RXFE) == 0U)
    {
        traceUartRxPush_((char)(UART0_DR & 0xFFU));
    }

    UART0_ICR = UART0_RXIC | UART0_RTIC;
    kTraceInputSignalFromISR();
}
#elif defined(QEMU_MACHINE_MICROBIT)
int kTraceUartGetc(char *chPtr)
{
    if (chPtr == 0)
    {
        return (0);
    }

    uart_init_once();
    if (traceUartRxPop_(chPtr) != 0)
    {
        return (1);
    }

    if (UART_EVENTS_RXDRDY == 0)
    {
        return (0);
    }

    *chPtr = (char)(UART_RXD & 0xFFUL);
    UART_EVENTS_RXDRDY = 0;
    return (1);
}

void kTraceUartRxEnable(void)
{
    uart_init_once();
    UART_EVENTS_RXDRDY = 0;
    UART_INTENSET = UART_INT_RXDRDY;
    uartNvicEnable_(UART0_IRQN);
}

void UART0_Handler(void)
{
    if (UART_EVENTS_RXDRDY != 0UL)
    {
        traceUartRxPush_((char)(UART_RXD & 0xFFUL));
        UART_EVENTS_RXDRDY = 0;
        kTraceInputSignalFromISR();
    }
}
#elif defined(STM32F103xB) || defined(RK_MCU_F103RB)
int kTraceUartGetc(char *chPtr)
{
    if ((chPtr == 0) || (kSTM32F103USART2Owner() != NULL))
    {
        return (0);
    }

    return traceUartRxPop_(chPtr);
}

static void traceUsart2Receive_(char ch)
{
    traceUartRxPush_(ch);
    kTraceInputSignalFromISR();
}

void kTraceUartRxEnable(void)
{
    kUartRxEnable(traceUsart2Receive_);
}
#elif defined(STM32F401xE) || defined(RK_MCU_F401RE)
int kTraceUartGetc(char *chPtr)
{
    if (chPtr == 0)
    {
        return (0);
    }

    stm32f401re_uart_init_once();
    if ((K_F401RE_USART2_SR & K_F401RE_USART2_SR_RXNE) == 0UL)
    {
        return (0);
    }

    *chPtr = (char)(K_F401RE_USART2_DR & 0xFFUL);
    return (1);
}

void kTraceUartRxEnable(void)
{
    stm32f401re_uart_init_once();
}
#elif defined(STM32F030x8) || defined(RK_MCU_F030R8)
int kTraceUartGetc(char *chPtr)
{
    if (chPtr == 0)
    {
        return (0);
    }

    stm32f030r8_uart_init_once();
    if ((K_F030R8_USART2_ISR & K_F030R8_USART_ISR_RXNE) == 0UL)
    {
        return (0);
    }

    *chPtr = (char)(K_F030R8_USART2_RDR & 0xFFUL);
    return (1);
}

void kTraceUartRxEnable(void)
{
    stm32f030r8_uart_init_once();
}
#else
int kTraceUartGetc(char *chPtr)
{
    (void)chPtr;
    return (0);
}

void kTraceUartRxEnable(void)
{
}
#endif

void kTraceUartWriteReply(char const *bufPtr, UINT len)
{
    /* A frame carries one piece of command output. Keep it contiguous on UART. */
    RK_CR_AREA
    RK_CR_ENTER
#if defined(STM32F103xB) || defined(RK_MCU_F103RB)
    if (kSTM32F103USART2Owner() != NULL)
    {
        RK_CR_EXIT
        return;
    }
#endif
    kPutc((char)RK_TRACE_CONSOLE_TAG);
    kPutc('K');
    kPutc('T');
    kPutc('R');
    kPutc((char)(len & 0xFFU));
    kPutc((char)(len >> 8U));
    for (UINT i = 0U; i < len; ++i)
    {
        kPutc(bufPtr[i]);
    }
    RK_CR_EXIT
}
#endif /* RK_CONF_TRACE */

int _write(int file, char const *bufPtr, int len)
{
    (void)file;
    RK_CR_AREA
    RK_CR_ENTER
#if defined(STM32F103xB) || defined(RK_MCU_F103RB)
    RK_TTY const *const ttyPtr = kSTM32F103USART2Owner();
    if (ttyPtr != NULL)
    {
        LONG const count = kDevWrite(&ttyPtr->device, bufPtr, (ULONG)len);
        RK_CR_EXIT
        return ((int)count);
    }
#endif
    for (int i = 0; i < len; i++)
    {
        kPutc(bufPtr[i]);
    }
    RK_CR_EXIT
    return (len);
}

void kPuts(const char *strPtr)
{
    while (*strPtr)
    {
        kPutc(*strPtr++);
    }
}
