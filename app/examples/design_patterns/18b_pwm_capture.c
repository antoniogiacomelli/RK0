/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "18b_pwm_capture"
#include "demo.h"

#define SNAPSHOT_READY 1UL
#define NUM_BUFFERS 2U

typedef struct
{
    ULONG sequence;
    ULONG periodCounts;
    ULONG highCounts;
    RK_TICK stamp;
    RK_BOOL valid;
} PWM_SNAPSHOT;

DECLARE_TASK(PwmMonitorTask, pwmMonitorTask)

static PWM_SNAPSHOT snapshots[NUM_BUFFERS];
static volatile UINT writeIndex;
static volatile RK_BOOL readyToRead;
static volatile ULONG captureSequence;

/* RM0008, TIM2/TIM3/TIM4. TIM3 OC1REF feeds ITR2 of both capture timers.
 * TIM2 counts the whole period. TIM4 counts only while that signal is high.
 * Both latch their counters on the same rising edge, without a jumper. */
#define RCC_APB1ENR RK_HW_REG(0x4002101CUL)
#define RCC_APB1RSTR RK_HW_REG(0x40021010UL)
#define TIM2(offset) RK_HW_REG(0x40000000UL + (offset))
#define TIM3(offset) RK_HW_REG(0x40000400UL + (offset))
#define TIM4(offset) RK_HW_REG(0x40000800UL + (offset))
#define CR1 0x00UL
#define CR2 0x04UL
#define SMCR 0x08UL
#define DIER 0x0CUL
#define SR 0x10UL
#define EGR 0x14UL
#define CCMR1 0x18UL
#define CCER 0x20UL
#define PSC 0x28UL
#define ARR 0x2CUL
#define CCR1 0x34UL
#define CAPTURE_HZ 50000UL
#define TIM2_IRQ 28U
#define CC1IF (1UL << 1U)
#define OVERCAPTURE (1UL << 9U)
#define OBSERVATIONS 10U

static USHORT previousRise, previousHigh;
static RK_BOOL haveRise;
static volatile ULONG overcaptures;
static ULONG skipped, redundant, invalid, heldAcrossInterrupts;
static UINT recorded;
static RK_BOOL saw80, saw50;
static struct
{
    PWM_SNAPSHOT sample;
    UINT readSlot, writeSlot;
    ULONG duty, duringRead;
} observations[OBSERVATIONS];

static VOID ConfigurePwmInputCapture(VOID)
{
    DesignPattCheck(RK_gSysCoreClock == 72000000UL, "72 MHz timer clock required");
    RK_HW_REG(0xE000E180UL) = 1UL << TIM2_IRQ;
    RCC_APB1ENR |= 7UL;
    (void)RCC_APB1ENR;
    RCC_APB1RSTR |= 7UL;
    RCC_APB1RSTR &= ~7UL;

    /* APB1 is divided by two, so the timer clock is twice PCLK1. */
    TIM2(PSC) = RK_gSysCoreClock / CAPTURE_HZ - 1UL;
    TIM2(ARR) = 0xFFFFUL;
    TIM2(SMCR) = 2UL << 4U; /* TS = ITR2, free-running counter */
    TIM2(CCMR1) = 3UL;      /* IC1 selects TRC */
    TIM2(CCER) = 1UL;       /* rising edge */
    TIM2(EGR) = 1UL;
    TIM2(SR) = 0UL;

    TIM4(PSC) = RK_gSysCoreClock / CAPTURE_HZ - 1UL;
    TIM4(ARR) = 0xFFFFUL;
    TIM4(SMCR) = (2UL << 4U) | 5UL; /* ITR2, gated mode */
    TIM4(CCMR1) = 3UL;
    TIM4(CCER) = 1UL;
    TIM4(EGR) = 1UL;
    TIM4(SR) = 0UL;

    TIM3(PSC) = RK_gSysCoreClock / CAPTURE_HZ - 1UL;
    TIM3(CR1) = 1UL << 7U;                   /* ARR preload */
    TIM3(CCMR1) = (6UL << 4U) | (1UL << 3U); /* PWM mode 1, CCR1 preload */
    TIM3(ARR) = 999UL;
    TIM3(CCR1) = 800UL;
    TIM3(EGR) = 1UL;
    TIM3(SR) = 0UL;
    TIM3(CCER) = 1UL;
    /* UG can itself drive TRGO while MMS is still in its reset mode.
       Discard pre-arming capture flags from configuring the generator. */
    TIM2(SR) = 0UL;
    TIM4(SR) = 0UL;
}

static VOID EnablePwmCaptureInterrupt(VOID)
{
    RK_CR_AREA
    RK_CR_ENTER((volatile BYTE *)0xE000E400UL)
    [TIM2_IRQ] = 0x50U;
    RK_HW_REG(0xE000E280UL) = 1UL << TIM2_IRQ;
    RK_HW_REG(0xE000E100UL) = 1UL << TIM2_IRQ;
    TIM2(DIER) = CC1IF;
    TIM2(CR1) = 1UL;
    TIM4(CR1) = 1UL;
    TIM3(CR2) = 4UL << 4U; /* TRGO = OC1REF */
    TIM3(CR1) |= 1UL;
    RK_CR_EXIT
}

static RK_BOOL ReadCompletedPwmCaptureAndClearIRQ(ULONG *period, ULONG *high)
{
    /* Reading each capture register acknowledges its CC1IF.
     * Subtraction in the 16-bit counter domain also handles wrap. */
    ULONG periodFlags = TIM2(SR);
    ULONG highFlags = TIM4(SR);
    USHORT rise = (USHORT)TIM2(CCR1);
    USHORT gated = (USHORT)TIM4(CCR1);
    periodFlags |= TIM2(SR) & OVERCAPTURE;
    highFlags |= TIM4(SR) & OVERCAPTURE;
    RK_BOOL valid = haveRise && (periodFlags & CC1IF) && (highFlags & CC1IF);
    if ((periodFlags | highFlags) & OVERCAPTURE)
    {
        ++overcaptures;
        TIM2(SR) = 0x5FUL; /* Clear overcapture flags, preserve pending captures. */
        TIM4(SR) = 0x5FUL;
        valid = RK_FALSE;
    }
    if (valid)
    {
        *period = (USHORT)(rise - previousRise);
        *high = (USHORT)(gated - previousHigh);
    }
    previousRise = rise;
    previousHigh = gated;
    haveRise = RK_TRUE;

    /* Stage both values for the next TIM3 update, never mid-pulse. */
    RK_BOOL nextShort = (captureSequence % 2UL) == 0UL;
    TIM3(ARR) = nextShort ? 499UL : 999UL;
    TIM3(CCR1) = nextShort ? 250UL : 800UL;
    return valid;
}

static VOID ReportSkippedObservations(ULONG count)
{
    skipped += count;
}

static VOID ReportInvalidPwmCapture(ULONG sequence)
{
    DesignPattCheck(sequence == 1UL && invalid == 0UL, "unexpected invalid capture");
    ++invalid;
}

static VOID ReportPwmMeasurement(ULONG duty, ULONG period, RK_TICK stamp)
{
    (void)stamp;
    RK_BOOL longPulse = period == 1000UL && duty == 800UL;
    RK_BOOL shortPulse = period == 500UL && duty == 500UL;
    DesignPattCheck(longPulse || shortPulse, "torn or unexpected PWM pair");
    saw80 |= longPulse;
    saw50 |= shortPulse;
    observations[recorded].duty = duty;
}

static VOID FinishCapture(VOID)
{
    RK_CR_AREA
    RK_CR_ENTER
    TIM2(DIER) = 0UL;
    TIM3(CR1) = 0UL;
    TIM2(CR1) = 0UL;
    TIM4(CR1) = 0UL;
    RK_HW_REG(0xE000E180UL) = 1UL << TIM2_IRQ;
    RK_CR_EXIT
    DesignPattLog("TIM3 OC1REF -> TIM2 period + TIM4 gated high | counter=%lu Hz", CAPTURE_HZ);
    DesignPattLog("seq=1 incomplete first cycle rejected");
    for (UINT i = 0U; i < recorded; ++i)
    {
        PWM_SNAPSHOT const *s = &observations[i].sample;
        DesignPattLog("seq=%lu tick=%lu read=%u write=%u period=%lu high=%lu duty=%lu/1000 hz=%lu "
                      "during-read=%lu",
                      s->sequence, s->stamp, observations[i].readSlot, observations[i].writeSlot,
                      s->periodCounts, s->highCounts, observations[i].duty,
                      CAPTURE_HZ / s->periodCounts, observations[i].duringRead);
    }
    DesignPattLog("skipped=%lu redundant=%lu overcapture=%lu stable-under-IRQ=%lu", skipped,
                  redundant, overcaptures, heldAcrossInterrupts);
    DesignPattCheck(saw80 && saw50 && invalid == 1UL && overcaptures == 0UL && skipped > 0UL &&
                        redundant > 0UL && heldAcrossInterrupts > 0UL,
                    "both waveforms, coalescing, redundant event and stable ownership");
    DemoPass();
}

VOID TIM2_IRQHandler(VOID)
{
    ULONG periodCounts = 0UL;
    ULONG highCounts = 0UL;
    RK_BOOL valid = ReadCompletedPwmCaptureAndClearIRQ(&periodCounts, &highCounts);

    /* Only this ISR writes the current write slot. */
    PWM_SNAPSHOT *snapshotPtr = &snapshots[writeIndex];
    snapshotPtr->sequence = ++captureSequence;
    snapshotPtr->periodCounts = periodCounts;
    snapshotPtr->highCounts = highCounts;
    snapshotPtr->stamp = kTickGet();
    snapshotPtr->valid = valid && periodCounts != 0UL && highCounts <= periodCounts;

    readyToRead = RK_TRUE;
    kEventSet(pwmMonitorTaskHandle, SNAPSHOT_READY);
}

VOID PwmMonitorTask(VOID *argsPtr)
{
    (void)argsPtr;
    UINT readIndex = 0U;
    ULONG previousSequence = 0UL;
    RK_BOOL havePrevious = RK_FALSE;

    /* All objects and indices are ready before capture interrupts start. */
    EnablePwmCaptureInterrupt();

    while (1)
    {
        DemoParkIfFinished();
        kEventGet(SNAPSHOT_READY, RK_EVENT_ANY, NULL, RK_WAIT_FOREVER);

        /* Force a publication between event consumption and the exchange.
           The pending event may then be redundant on the next iteration. */
        if (previousSequence == 1UL)
            kSleep(4U);
        RK_BOOL acquired = RK_FALSE;

        RK_CR_AREA
        RK_CR_ENTER

        if (readyToRead)
        {
            UINT oldReadIndex = readIndex;
            readIndex = writeIndex;
            writeIndex = oldReadIndex;
            readyToRead = RK_FALSE;
            acquired = RK_TRUE;
        }

        RK_CR_EXIT

        if (!acquired)
        {
            ++redundant;
            continue; /* A notification may have already been satisfied. */
        }

        /* The ISR can now update the other slot, not this one. */
        PWM_SNAPSHOT const *snapshotPtr = &snapshots[readIndex];

        if (havePrevious)
        {
            ULONG advance = snapshotPtr->sequence - previousSequence;
            DesignPattCheck(advance != 0UL && advance < 0x80000000UL, "monotonic capture sequence");
            if (advance > 1UL)
            {
                ReportSkippedObservations(advance - 1UL);
            }
        }
        previousSequence = snapshotPtr->sequence;
        havePrevious = RK_TRUE;

        if (snapshotPtr->valid)
        {
            ULONG primask;
            __asm__ volatile("mrs %0, primask" : "=r"(primask)::"memory");
            DesignPattCheck(primask == 0UL, "analysis with interrupts enabled");
            PWM_SNAPSHOT old = *snapshotPtr;
            ULONG before = captureSequence;
            /* Delay after the first valid acquisition so the pending event
               can be consumed immediately. Then stress each held read slot. */
            if (recorded != 0U)
                kSleep(4U);
            ULONG duringRead = captureSequence - before;
            if (duringRead != 0UL)
                ++heldAcrossInterrupts;
            DesignPattCheck(snapshotPtr->sequence == old.sequence &&
                                snapshotPtr->highCounts == old.highCounts &&
                                snapshotPtr->periodCounts == old.periodCounts &&
                                snapshotPtr->stamp == old.stamp && snapshotPtr->valid == old.valid,
                            "read slot changed during analysis");
            DesignPattCheck(readIndex != writeIndex, "exclusive slot ownership");
            if (!((old.periodCounts == 1000UL && old.highCounts == 800UL) ||
                  (old.periodCounts == 500UL && old.highCounts == 250UL)))
            {
                DesignPattLog("unexpected seq=%lu period=%lu high=%lu", old.sequence,
                              old.periodCounts, old.highCounts);
            }
            DesignPattCheck((old.periodCounts == 1000UL && old.highCounts == 800UL) ||
                                (old.periodCounts == 500UL && old.highCounts == 250UL),
                            "complete period and high-time pair");
            observations[recorded].sample = old;
            observations[recorded].readSlot = readIndex;
            observations[recorded].writeSlot = writeIndex;
            observations[recorded].duringRead = duringRead;
            ULONG dutyPermille =
                (ULONG)(((ULLONG)snapshotPtr->highCounts * 1000ULL) / snapshotPtr->periodCounts);
            ReportPwmMeasurement(dutyPermille, snapshotPtr->periodCounts, snapshotPtr->stamp);
            if (++recorded == OBSERVATIONS)
                FinishCapture();
        }
        else
        {
            ReportInvalidPwmCapture(snapshotPtr->sequence);
        }

        /* All accesses to the read slot end before the next exchange.
           Do not retain snapshotPtr or hand it to asynchronous DMA. */
    }
}

VOID kApplicationInit(VOID)
{
    writeIndex = 1U;
    readyToRead = RK_FALSE;
    captureSequence = 0UL;
    INIT_TASK(PwmMonitorTask, pwmMonitorTask, 4U);
    /* Configure TIM2 PWM input capture with its IRQ disabled. */
    ConfigurePwmInputCapture();
}
