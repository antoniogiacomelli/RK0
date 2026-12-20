/* SPDX-License-Identifier: Apache-2.0 */
#include <kstm32f103rb_devices.h>
#include <limits.h>

/* STM32F103xB peripheral register map, RM0008. */
#define RCC_APB2RSTR RK_HW_REG(0x4002100CUL)
#define RCC_APB1RSTR RK_HW_REG(0x40021010UL)
#define RCC_APB2ENR  RK_HW_REG(0x40021018UL)
#define RCC_APB1ENR  RK_HW_REG(0x4002101CUL)
#define RCC_CFGR     RK_HW_REG(0x40021004UL)
#define RCC_CSR      RK_HW_REG(0x40021024UL)
#define AFIO_MAPR    RK_HW_REG(0x40010004UL)
#define GPIOA_ODR    RK_HW_REG(0x4001080CUL)
#define FLASH_OBR    RK_HW_REG(0x4002201CUL)

#define RCC_TIM2   (1UL << 0)
#define TIM2_IRQ   28U

#define USART_SR(port)  RK_HW_REG((port)->base + 0x00UL)
#define USART_DR(port)  RK_HW_REG((port)->base + 0x04UL)
#define USART_BRR(port) RK_HW_REG((port)->base + 0x08UL)
#define USART_CR1(port) RK_HW_REG((port)->base + 0x0CUL)
#define USART_CR2(port) RK_HW_REG((port)->base + 0x10UL)
#define USART_CR3(port) RK_HW_REG((port)->base + 0x14UL)
#define USART_SR_ERROR 0xFUL
#define USART_SR_RXNE  (1UL << 5)
#define USART_SR_TC    (1UL << 6)
#define USART_SR_TXE   (1UL << 7)
#define USART_CR1_RXNEIE (1UL << 5)
#define USART_CR1_TXEIE  (1UL << 7)
#define USART_CR1_PEIE   (1UL << 8)
#define USART_CR1_PS     (1UL << 9)
#define USART_CR1_PCE    (1UL << 10)
#define USART_CR1_M      (1UL << 12)
#define USART_CR1_UE     (1UL << 13)

#define TIM2_CR1  RK_HW_REG(0x40000000UL)
#define TIM2_DIER RK_HW_REG(0x4000000CUL)
#define TIM2_SR   RK_HW_REG(0x40000010UL)
#define TIM2_EGR  RK_HW_REG(0x40000014UL)
#define TIM2_PSC  RK_HW_REG(0x40000028UL)
#define TIM2_ARR  RK_HW_REG(0x4000002CUL)
#define TIM_CR1_CEN (1UL << 0)
#define TIM_CR1_URS (1UL << 2)
#define TIM_CR1_OPM (1UL << 3)
#define TIM_UPDATE  (1UL << 0)

#define IWDG_KR  RK_HW_REG(0x40003000UL)
#define IWDG_PR  RK_HW_REG(0x40003004UL)
#define IWDG_RLR RK_HW_REG(0x40003008UL)
#define IWDG_SR  RK_HW_REG(0x4000300CUL)
#define IWDG_START   0xCCCCUL
#define IWDG_UNLOCK  0x5555UL
#define IWDG_REFRESH 0xAAAAUL
#define RCC_LSION    (1UL << 0)
#define RCC_LSIRDY   (1UL << 1)
#define RCC_IWDGRSTF (1UL << 29)
#define FLASH_IWDG_SW (1UL << 2)

typedef struct
{
    ULONG base;
    ULONG clockReg;
    ULONG resetReg;
    ULONG clockBit;
    ULONG gpioReg;
    ULONG remapBit;
    UINT txPin;
    UINT apbShift;
    UINT irq;
    RK_TTY *owner;
} USART_PORT;

static USART_PORT USART1_ = {
    .base = 0x40013800UL, .clockReg = 0x40021018UL,
    .resetReg = 0x4002100CUL, .clockBit = 1UL << 14,
    .gpioReg = 0x40010804UL, .remapBit = 1UL << 2,
    .txPin = 9U, .apbShift = 11U, .irq = 37U
};
static USART_PORT USART2_ = {
    .base = 0x40004400UL, .clockReg = 0x4002101CUL,
    .resetReg = 0x40021010UL, .clockBit = 1UL << 17,
    .gpioReg = 0x40010800UL, .remapBit = 1UL << 3,
    .txPin = 2U, .apbShift = 8U, .irq = 38U
};
static BYTE USART2PreviousPriority_;
static RK_TIMER_DEVICE *TIM2Owner_;
static RK_BOOL IWDGClaimed_;
static ULONG IWDGPrescaler_;
static ULONG IWDGReload_;

static ULONG APBDivider_(UINT shift)
{
    ULONG const bits = (RCC_CFGR >> shift) & 7UL;
    return ((bits < 4UL) ? 1UL : (1UL << (bits - 3UL)));
}

static UINT IRQPriority_(VOID const *context)
{
    RK_STM32F103_IRQ_CONFIG const *const config = context;
    return ((config == NULL) ? 5U : config->irqPriority);
}

static RK_BOOL IRQPrioritySupported_(UINT priority)
{
    /* PendSV must never preempt a peripheral ISR that can wake a task. */
    BYTE const pendSV = *(volatile BYTE *)0xE000ED22UL;
    return ((RK_BOOL)((priority < 16U) && ((priority << 4U) <= pendSV)));
}

static VOID IRQClear_(UINT irq)
{
    RK_HW_REG(0xE000E280UL + 4UL * (irq / 32U)) = 1UL << (irq % 32U);
}

static VOID IRQDisable_(UINT irq)
{
    RK_HW_REG(0xE000E180UL + 4UL * (irq / 32U)) = 1UL << (irq % 32U);
    RK_DSB
    RK_ISB
    IRQClear_(irq);
}

static VOID IRQEnable_(UINT irq, UINT priority)
{
    volatile BYTE *const priorities = (volatile BYTE *)0xE000E400UL;
    priorities[irq] = (BYTE)(priority << 4U);
    IRQClear_(irq);
    RK_HW_REG(0xE000E100UL + 4UL * (irq / 32U)) = 1UL << (irq % 32U);
}

static RK_ERR USARTOpen_(USART_PORT *port, VOID const *context, RK_TTY *tty,
                         RK_TTY_LINE const *line)
{
    if (port->owner != NULL)
        return (RK_DEV_ERR_BUSY);
    UINT const priority = IRQPriority_(context);
    if (!IRQPrioritySupported_(priority))
        return (RK_ERR_INVALID_PRIO);
    ULONG const clock = RK_gSysCoreClock / APBDivider_(port->apbShift);
    /* Oversampling by 16: BRR encodes clock/baud in units of 1/16. */
    if (line->baud == 0UL)
        return (RK_ERR_INVALID_PARAM);
    ULLONG const brr = ((ULLONG)clock + line->baud / 2UL) / line->baud;
    if ((brr < 16ULL) || (brr > 65535ULL))
        return (RK_ERR_INVALID_PARAM);

    /* Allow a previous console transmission to finish before taking over. */
    if (((RK_HW_REG(port->clockReg) & port->clockBit) != 0UL) &&
        ((USART_CR1(port) & (USART_CR1_UE | (1UL << 3))) == (USART_CR1_UE | (1UL << 3))) &&
        ((USART_SR(port) & USART_SR_TC) == 0UL))
        return (RK_DEV_ERR_BUSY);

    RCC_APB2ENR |= (1UL << 0) | (1UL << 2); /* AFIO, GPIOA */
    (void)RCC_APB2ENR;
    if ((AFIO_MAPR & port->remapBit) != 0UL)
        return (RK_DEV_ERR_UNSUPPORTED); /* Default pins. */
    RK_HW_REG(port->clockReg) |= port->clockBit;
    (void)RK_HW_REG(port->clockReg);
    IRQDisable_(port->irq);
    RK_HW_REG(port->resetReg) |= port->clockBit;
    RK_HW_REG(port->resetReg) &= ~port->clockBit;

    UINT const txShift = (port->txPin % 8U) * 4U;
    /* TX alternate-function push-pull, RX pull-up input. */
    GPIOA_ODR |= 1UL << (port->txPin + 1U);
    RK_HW_REG(port->gpioReg) = (RK_HW_REG(port->gpioReg) & ~(0xFFUL << txShift)) |
                               (0x8BUL << txShift);
    USART_BRR(port) = (ULONG)brr;
    USART_CR2(port) = (line->stopBits == 2U) ? (2UL << 12) : 0UL;
    USART_CR3(port) = 1UL; /* EIE: framing, noise and overrun interrupts */
    ULONG cr1 = USART_CR1_UE | USART_CR1_RXNEIE | (1UL << 3) | (1UL << 2);
    if (line->parity != RK_TTY_PARITY_NONE)
    {
        cr1 |= USART_CR1_M | USART_CR1_PCE | USART_CR1_PEIE;
        if (line->parity == RK_TTY_PARITY_ODD)
            cr1 |= USART_CR1_PS;
    }
    port->owner = tty;
    USART_CR1(port) = cr1;
    IRQEnable_(port->irq, priority);
    return (RK_ERR_SUCCESS);
}

static VOID USARTClose_(USART_PORT *port)
{
    IRQDisable_(port->irq);
    USART_CR1(port) = 0UL;
    USART_CR3(port) = 0UL;
    RK_HW_REG(port->clockReg) &= ~port->clockBit;
    port->owner = NULL;
    /* Release TX and RX to floating inputs. GPIOA and AFIO are shared. */
    UINT const txShift = (port->txPin % 8U) * 4U;
    RK_HW_REG(port->gpioReg) = (RK_HW_REG(port->gpioReg) & ~(0xFFUL << txShift)) |
                               (0x44UL << txShift);
}

static VOID USARTTxInterrupt_(USART_PORT const *port, RK_BOOL enabled)
{
    if (enabled)
        USART_CR1(port) |= USART_CR1_TXEIE;
    else
        USART_CR1(port) &= ~USART_CR1_TXEIE;
}

static RK_BOOL USARTTxIdle_(USART_PORT const *port)
{
    return ((RK_BOOL)((USART_SR(port) & USART_SR_TC) != 0UL));
}

static RK_BOOL USARTIRQ_(USART_PORT const *port)
{
    RK_TTY *const tty = port->owner;
    if (tty == NULL)
        return (RK_FALSE);
    ULONG const status = USART_SR(port);
    ULONG const errors = status & USART_SR_ERROR;
    if ((status & (USART_SR_RXNE | USART_SR_ERROR)) != 0UL)
    {
        /* SR followed by DR clears RXNE and the receive error flags. */
        BYTE const byte = (BYTE)USART_DR(port);
        if (errors != 0UL)
            kTTYReportRxErrorFromISR(tty, errors);
        /* An overrun can coexist with a valid byte already in DR. */
        if (((status & USART_SR_RXNE) != 0UL) &&
            ((errors & (RK_TTY_ERROR_PARITY | RK_TTY_ERROR_FRAMING |
                        RK_TTY_ERROR_NOISE)) == 0UL))
            kTTYReceiveFromISR(tty, &byte, 1UL);
    }
    if (((status & USART_SR_TXE) != 0UL) && ((USART_CR1(port) & USART_CR1_TXEIE) != 0UL))
    {
        BYTE byte;
        if (kTTYTransmitFromISR(tty, &byte))
            USART_DR(port) = byte;
    }
    return (RK_TRUE);
}

// cppcheck-suppress constParameterCallback
static RK_ERR USART1Open_(VOID *context, RK_TTY *tty, RK_TTY_LINE const *line)
{
    return (USARTOpen_(&USART1_, context, tty, line));
}

static VOID USART1Close_(VOID *context)
{
    (void)context;
    USARTClose_(&USART1_);
}

static VOID USART1TxInterrupt_(VOID *context, RK_BOOL enabled)
{
    (void)context;
    USARTTxInterrupt_(&USART1_, enabled);
}

static RK_BOOL USART1TxIdle_(VOID const *context)
{
    (void)context;
    return (USARTTxIdle_(&USART1_));
}

RK_TTY_PORT_OPS const RK_STM32F103_USART1_OPS = {
    .open = USART1Open_, .close = USART1Close_,
    .txInterrupt = USART1TxInterrupt_, .txIdle = USART1TxIdle_
};

VOID kSTM32F103USART1IRQ(VOID)
{
    USARTIRQ_(&USART1_);
}

// cppcheck-suppress constParameterCallback
static RK_ERR USART2Open_(VOID *context, RK_TTY *tty, RK_TTY_LINE const *line)
{
    volatile BYTE const *const priorities = (volatile BYTE *)0xE000E400UL;
    BYTE const previous = priorities[USART2_.irq];
    RK_ERR const err = USARTOpen_(&USART2_, context, tty, line);
    if (err == RK_ERR_SUCCESS)
        USART2PreviousPriority_ = previous;
    return (err);
}

/* An application console can restore its own configuration after release. */
RK_FUNC_WEAK VOID kSTM32F103USART2ConsoleResume(VOID)
{
}

static VOID USART2Close_(VOID *context)
{
    (void)context;
    USARTClose_(&USART2_);
    volatile BYTE *const priorities = (volatile BYTE *)0xE000E400UL;
    priorities[USART2_.irq] = USART2PreviousPriority_;
    kSTM32F103USART2ConsoleResume();
}

static VOID USART2TxInterrupt_(VOID *context, RK_BOOL enabled)
{
    (void)context;
    USARTTxInterrupt_(&USART2_, enabled);
}

static RK_BOOL USART2TxIdle_(VOID const *context)
{
    (void)context;
    return (USARTTxIdle_(&USART2_));
}

RK_TTY_PORT_OPS const RK_STM32F103_USART2_OPS = {
    .open = USART2Open_, .close = USART2Close_,
    .txInterrupt = USART2TxInterrupt_, .txIdle = USART2TxIdle_
};

RK_TTY *kSTM32F103USART2Owner(VOID)
{
    return (USART2_.owner);
}

RK_BOOL kSTM32F103USART2IRQ(VOID)
{
    return (USARTIRQ_(&USART2_));
}

// cppcheck-suppress constParameterCallback
static RK_ERR TIM2Configure_(VOID *context, RK_TIMER_DEVICE *timer,
                             RK_TIMER_DEVICE_CONFIG const *config, ULONG *actualUs)
{
    if ((TIM2Owner_ != NULL) && (TIM2Owner_ != timer))
        return (RK_DEV_ERR_BUSY);
    UINT const priority = IRQPriority_(context);
    if (!IRQPrioritySupported_(priority))
        return (RK_ERR_INVALID_PRIO);
    ULONG const divider = APBDivider_(8U);
    ULONG const clock = (RK_gSysCoreClock / divider) * ((divider == 1UL) ? 1UL : 2UL);
    if ((clock == 0UL) || (config->periodUs == 0UL))
        return (RK_ERR_INVALID_PARAM);
    ULLONG const cycles = ((ULLONG)clock * config->periodUs + 999999ULL) / 1000000ULL;
    if (cycles > (65536ULL * 65536ULL))
        return (RK_ERR_INVALID_PARAM);
    ULONG const psc = (ULONG)((cycles + 65535ULL) / 65536ULL);
    ULONG count = (ULONG)((cycles + psc - 1ULL) / psc);
    /* ARR = 0 blocks the counter on STM32F1. */
    if (count < 2UL)
        count = 2UL;
    ULLONG const rounded = ((ULLONG)psc * count * 1000000ULL + clock - 1ULL) / clock;
    if (rounded > ULONG_MAX)
        return (RK_ERR_INVALID_PARAM);

    RCC_APB1ENR |= RCC_TIM2;
    (void)RCC_APB1ENR;
    IRQDisable_(TIM2_IRQ);
    RCC_APB1RSTR |= RCC_TIM2;
    RCC_APB1RSTR &= ~RCC_TIM2;
    TIM2_CR1 = TIM_CR1_URS | (config->periodic ? 0UL : TIM_CR1_OPM);
    TIM2_PSC = psc - 1UL;
    TIM2_ARR = count - 1UL;
    TIM2_EGR = TIM_UPDATE; /* Transfer PSC and initialize CNT. */
    TIM2_SR = 0UL;
    TIM2Owner_ = timer;
    *actualUs = (ULONG)rounded;
    IRQEnable_(TIM2_IRQ, priority);
    return (RK_ERR_SUCCESS);
}

static VOID TIM2Start_(VOID *context)
{
    (void)context;
    TIM2_EGR = TIM_UPDATE; /* Restart both the counter and prescaler. */
    TIM2_SR = 0UL;
    IRQClear_(TIM2_IRQ);
    TIM2_DIER = TIM_UPDATE;
    TIM2_CR1 |= TIM_CR1_CEN;
}

static VOID TIM2Stop_(VOID *context)
{
    (void)context;
    TIM2_CR1 &= ~TIM_CR1_CEN;
    TIM2_DIER = 0UL;
    TIM2_SR = 0UL;
    IRQClear_(TIM2_IRQ);
}

static VOID TIM2Close_(VOID *context)
{
    TIM2Stop_(context);
    IRQDisable_(TIM2_IRQ);
    RCC_APB1ENR &= ~RCC_TIM2;
    TIM2Owner_ = NULL;
}

RK_TIMER_DEVICE_PORT_OPS const RK_STM32F103_TIM2_OPS = {
    .configure = TIM2Configure_, .start = TIM2Start_,
    .stop = TIM2Stop_, .close = TIM2Close_
};

VOID kSTM32F103TIM2IRQ(VOID)
{
    RK_TIMER_DEVICE *const timer = TIM2Owner_;
    if ((timer != NULL) && ((TIM2_SR & TIM_UPDATE) != 0UL))
    {
        TIM2_SR = 0UL;
        kTimerDeviceExpiredFromISR(timer);
    }
}

// cppcheck-suppress constParameterCallback
static RK_ERR IWDGOpen_(VOID *context, RK_WATCHDOG_CONFIG const *config,
                        ULONG *actualMs, RK_BOOL *watchdogReset)
{
    if (IWDGClaimed_)
        return (RK_DEV_ERR_BUSY);
    if ((FLASH_OBR & FLASH_IWDG_SW) == 0UL)
        return (RK_DEV_ERR_UNSUPPORTED); /* Requires software-start option byte. */
    RK_STM32F103_IWDG_CONFIG const *const portConfig = context;
    ULONG const clock = (portConfig == NULL) ? 40000UL : portConfig->lsiHz;
    if ((clock == 0UL) || (config->timeoutMs == 0UL))
        return (RK_ERR_INVALID_PARAM);

    ULLONG const cycles = ((ULLONG)clock * config->timeoutMs + 999ULL) / 1000ULL;
    ULONG divisor = 4UL;
    ULONG prescaler = 0UL;
    while ((cycles > (ULLONG)divisor * 4096ULL) && (prescaler < 6UL))
    {
        prescaler++;
        divisor *= 2UL;
    }
    ULLONG const count = (cycles + divisor - 1ULL) / divisor;
    if (count > 4096ULL)
        return (RK_ERR_INVALID_PARAM);
    ULLONG const rounded = (count * divisor * 1000ULL + clock - 1ULL) / clock;
    if (rounded > ULONG_MAX)
        return (RK_ERR_INVALID_PARAM);
    IWDGPrescaler_ = prescaler;
    IWDGReload_ = (ULONG)count - 1UL;
    *actualMs = (ULONG)rounded;
    *watchdogReset = (RK_BOOL)((RCC_CSR & RCC_IWDGRSTF) != 0UL);
    IWDGClaimed_ = RK_TRUE;
    return (RK_ERR_SUCCESS);
}

static RK_ERR IWDGStart_(VOID *context, RK_BOOL *running)
{
    (void)context;
    /* Enable and wait for LSI with interrupts enabled. */
    RK_CR_AREA
    RK_CR_ENTER
    RCC_CSR |= RCC_LSION;
    RK_CR_EXIT
    ULONG attempts = RK_gSysCoreClock / 100UL + 1UL;
    while ((RCC_CSR & RCC_LSIRDY) == 0UL)
    {
        if (--attempts == 0UL)
            return (RK_DEV_ERR_IO);
    }

    RK_CR_ENTER
    IWDG_KR = IWDG_START;
    *running = RK_TRUE;
    IWDG_KR = IWDG_UNLOCK;
    IWDG_PR = IWDGPrescaler_;
    IWDG_RLR = IWDGReload_;
    RK_CR_EXIT
    attempts = RK_gSysCoreClock / 100UL + 1UL;
    while ((IWDG_SR & 3UL) != 0UL)
    {
        if (--attempts == 0UL)
        {
            IWDG_KR = IWDG_REFRESH;
            return (RK_DEV_ERR_IO);
        }
    }
    IWDG_KR = IWDG_REFRESH;
    return (RK_ERR_SUCCESS);
}

static VOID IWDGRefresh_(VOID *context)
{
    (void)context;
    IWDG_KR = IWDG_REFRESH;
}

static VOID IWDGClose_(VOID *context)
{
    (void)context;
    IWDGClaimed_ = RK_FALSE;
}

RK_WATCHDOG_PORT_OPS const RK_STM32F103_IWDG_OPS = {
    .open = IWDGOpen_, .start = IWDGStart_,
    .refresh = IWDGRefresh_, .close = IWDGClose_
};
