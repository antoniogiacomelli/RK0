/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "18a_frame_barrier"
#include "demo.h"

#define REGION_PIXELS 128U
DECLARE_TASK(MeasurementPanelTask, measurementPanelTask)
DECLARE_TASK(StatusPanelTask, statusPanelTask)
DECLARE_TASK(DisplayTask, displayTask)
static RK_BARRIER readyToRead, readyToOverwrite;
static USHORT frame[2][REGION_PIXELS];

static ULONG measurementGeneration, statusGeneration, displayed;
static RK_BOOL readingFrame;
static VOID RenderMeasurementRegion(USHORT *region, UINT pixels)
{
    DesignPattCheck(!readingFrame, "measurement region not reused during transfer");
    ++measurementGeneration;
    for (UINT i = 0U; i < pixels; ++i)
        region[i] = (USHORT)measurementGeneration;
    DesignPattLog("tick=%lu measurement frame=%lu", kTickGet(), measurementGeneration);
}
static VOID RenderStatusRegion(USHORT *region, UINT pixels)
{
    DesignPattCheck(!readingFrame, "status region not reused during transfer");
    kSleep(2U);
    ++statusGeneration;
    for (UINT i = 0U; i < pixels; ++i)
        region[i] = (USHORT)(100UL + statusGeneration);
    DesignPattLog("tick=%lu status frame=%lu", kTickGet(), statusGeneration);
}
static VOID PresentFrameAndWaitForCompletion(USHORT regions[2][REGION_PIXELS], ULONG bytes)
{
    DesignPattCheck(bytes == sizeof frame, "frame size");
    ++displayed;
    readingFrame = RK_TRUE;
    DesignPattLog("tick=%lu display begins frame=%lu", kTickGet(), displayed);
    kSleep(5U);
    for (UINT i = 0U; i < REGION_PIXELS; ++i)
        DesignPattCheck(regions[0][i] == displayed && regions[1][i] == 100UL + displayed,
                  "frame intact through transfer");
    readingFrame = RK_FALSE;
    DesignPattLog("tick=%lu display completed frame=%lu", kTickGet(), displayed);
    if (displayed == 3UL)
        DemoPass();
}

VOID MeasurementPanelTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        RenderMeasurementRegion(frame[0], REGION_PIXELS);
        kBarrierWait(&readyToRead);
        kBarrierWait(&readyToOverwrite);
    }
}

VOID StatusPanelTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        RenderStatusRegion(frame[1], REGION_PIXELS);
        kBarrierWait(&readyToRead);
        kBarrierWait(&readyToOverwrite);
    }
}

VOID DisplayTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        kBarrierWait(&readyToRead);
        /* Driver returns after its final read of frame, including DMA. */
        PresentFrameAndWaitForCompletion(frame, sizeof frame);
        kBarrierWait(&readyToOverwrite);
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(MeasurementPanelTask, measurementPanelTask, 5U);
    INIT_TASK(StatusPanelTask, statusPanelTask, 6U);
    INIT_TASK(DisplayTask, displayTask, 8U);
    DesignPattRequire(kBarrierInit(&readyToRead, 3U), "kBarrierInit");
    DesignPattRequire(kBarrierInit(&readyToOverwrite, 3U), "kBarrierInit");
}
