/* SPDX-License-Identifier: Apache-2.0
 * Encoder functions below are copied unchanged from RK0 core/src/ktrace.c.
 * (C) 2026 Antonio Giacomelli <dev@kernel0.org>
 * Source: fc0797645e13ef5ed958ee6a66e3d6d52c76a1d2
 * Harness types and inputs isolate the wire encoder from the target platform.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
typedef uint8_t BYTE;
typedef uint8_t RK_TID;
typedef uint8_t RK_PRIO;
typedef unsigned int UINT;
typedef uint32_t ULONG;
typedef uint32_t RK_TICK;
typedef uint32_t RK_OBJ_ID;
typedef char CHAR;
typedef void VOID;
typedef int RK_BOOL;
#define RK_TRUE 1
#define RK_FALSE 0
#define RK_NAME_SIZE 8U
#define RK_TRACE_FRAME_MAGIC_0 ((BYTE)'R')
#define RK_TRACE_FRAME_MAGIC_1 ((BYTE)'K')
#define RK_TRACE_FRAME_MAGIC_2 ((BYTE)'T')
#define RK_TRACE_FRAME_MAGIC_3 ((BYTE)'R')
#define RK_TRACE_FRAME_VERSION 1U
#define RK_TRACE_OVERFLOW_OBJECT 1U
#define RK_TRACE_OVERFLOW_TASK_PRIO 2U
#define RK_TRACE_OVERFLOW_TASK_OVERRUN 3U
typedef struct {
    RK_TICK tick;
    ULONG actorCycle;
    ULONG value;
    int16_t result;
    BYTE op;
    RK_TID actorPid;
} RK_TRACE_RECORD_INFO;
typedef struct {
    RK_TICK tick;
    ULONG actorCycle;
    RK_TID actorPid;
    RK_PRIO oldPriority;
    RK_PRIO newPriority;
    RK_PRIO nominalPriority;
} RK_TRACE_PRIO_RECORD_INFO;
typedef struct {
    RK_TICK tick;
    ULONG actorCycle;
    RK_TID actorPid;
    BYTE overrunKind;
    RK_TICK period;
    RK_TICK lateBy;
    ULONG skipped;
    ULONG total;
} RK_TRACE_OVERRUN_RECORD_INFO;
typedef struct {
    BYTE kind;
    ULONG sequence;
    RK_OBJ_ID objID;
    RK_TID tid;
    CHAR name[RK_NAME_SIZE];
    VOID const *subjectPtr;
    ULONG dropped;
    RK_TRACE_RECORD_INFO objectRecord;
    RK_TRACE_PRIO_RECORD_INFO prioRecord;
    RK_TRACE_OVERRUN_RECORD_INFO overrunRecord;
} RK_TRACE_OVERFLOW_INFO;
static CHAR const *kTraceActorName_(RK_TID tid) {
    static CHAR const names[3][RK_NAME_SIZE] = {"?", "Client", "Server"};
    return names[tid < 3 ? tid : 0];
}
static UINT kTraceFramePutU8_(BYTE *const bufPtr, UINT const offset,
                              BYTE const value)
{
    bufPtr[offset] = value;
    return (offset + 1U);
}

static UINT kTraceFramePutU16_(BYTE *const bufPtr, UINT const offset,
                               UINT const value)
{
    bufPtr[offset] = (BYTE)(value & 0xFFU);
    bufPtr[offset + 1U] = (BYTE)((value >> 8U) & 0xFFU);
    return (offset + 2U);
}

static UINT kTraceFramePutU32_(BYTE *const bufPtr, UINT const offset,
                               ULONG const value)
{
    bufPtr[offset] = (BYTE)(value & 0xFFUL);
    bufPtr[offset + 1U] = (BYTE)((value >> 8U) & 0xFFUL);
    bufPtr[offset + 2U] = (BYTE)((value >> 16U) & 0xFFUL);
    bufPtr[offset + 3U] = (BYTE)((value >> 24U) & 0xFFUL);
    return (offset + 4U);
}

static UINT kTraceFramePutName_(BYTE *const bufPtr, UINT offset,
                                CHAR const *const namePtr)
{
    for (UINT i = 0U; i < RK_NAME_SIZE; i++)
    {
        offset = kTraceFramePutU8_(bufPtr, offset, (BYTE)namePtr[i]);
    }
    return (offset);
}

static UINT kTraceFramePutActorName_(BYTE *const bufPtr, UINT const offset,
                                     RK_TID const tid)
{
    return (kTraceFramePutName_(bufPtr, offset, kTraceActorName_(tid)));
}

static UINT kTraceFrameChecksum_(BYTE const *const bufPtr, UINT const len)
{
    UINT sum = 0U;

    for (UINT i = 0U; i < len; i++)
    {
        sum = (sum + (UINT)bufPtr[i]) & 0xFFFFU;
    }
    return (sum);
}

static RK_BOOL kTraceOverflowFrameBuild_(
    RK_TRACE_OVERFLOW_INFO const *const infoPtr, BYTE *const framePtr,
    UINT *const lenPtr)
{
    UINT offset = 0U;
    UINT checksum = 0U;

    if ((infoPtr == NULL) || (framePtr == NULL) || (lenPtr == NULL))
    {
        return (RK_FALSE);
    }

    offset = kTraceFramePutU8_(framePtr, offset, RK_TRACE_FRAME_MAGIC_0);
    offset = kTraceFramePutU8_(framePtr, offset, RK_TRACE_FRAME_MAGIC_1);
    offset = kTraceFramePutU8_(framePtr, offset, RK_TRACE_FRAME_MAGIC_2);
    offset = kTraceFramePutU8_(framePtr, offset, RK_TRACE_FRAME_MAGIC_3);
    offset = kTraceFramePutU8_(framePtr, offset, RK_TRACE_FRAME_VERSION);
    offset = kTraceFramePutU8_(framePtr, offset, (BYTE)infoPtr->kind);
    offset = kTraceFramePutU16_(framePtr, offset, 0U);
    offset = kTraceFramePutU32_(framePtr, offset, infoPtr->sequence);
    offset = kTraceFramePutU32_(framePtr, offset, infoPtr->dropped);
    offset =
        kTraceFramePutU32_(framePtr, offset, (ULONG)infoPtr->subjectPtr);
    offset = kTraceFramePutName_(framePtr, offset, infoPtr->name);

    if (infoPtr->kind == RK_TRACE_OVERFLOW_OBJECT)
    {
        RK_TRACE_RECORD_INFO const *const recordPtr = &infoPtr->objectRecord;
        offset = kTraceFramePutU32_(framePtr, offset, infoPtr->objID);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->tick);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->actorCycle);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->value);
        offset =
            kTraceFramePutU16_(framePtr, offset, (UINT)recordPtr->result);
        offset = kTraceFramePutU8_(framePtr, offset, recordPtr->op);
        offset = kTraceFramePutU8_(framePtr, offset, recordPtr->actorPid);
        offset =
            kTraceFramePutActorName_(framePtr, offset, recordPtr->actorPid);
    }
    else if (infoPtr->kind == RK_TRACE_OVERFLOW_TASK_PRIO)
    {
        RK_TRACE_PRIO_RECORD_INFO const *const recordPtr =
            &infoPtr->prioRecord;
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->tick);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->actorCycle);
        offset = kTraceFramePutU8_(framePtr, offset, infoPtr->tid);
        offset = kTraceFramePutU8_(framePtr, offset, recordPtr->actorPid);
        offset = kTraceFramePutU8_(framePtr, offset, recordPtr->oldPriority);
        offset = kTraceFramePutU8_(framePtr, offset, recordPtr->newPriority);
        offset =
            kTraceFramePutU8_(framePtr, offset, recordPtr->nominalPriority);
        offset =
            kTraceFramePutActorName_(framePtr, offset, recordPtr->actorPid);
    }
    else if (infoPtr->kind == RK_TRACE_OVERFLOW_TASK_OVERRUN)
    {
        RK_TRACE_OVERRUN_RECORD_INFO const *const recordPtr =
            &infoPtr->overrunRecord;
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->tick);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->actorCycle);
        offset = kTraceFramePutU8_(framePtr, offset, recordPtr->actorPid);
        offset = kTraceFramePutU8_(framePtr, offset, recordPtr->overrunKind);
        offset =
            kTraceFramePutActorName_(framePtr, offset, recordPtr->actorPid);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->period);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->lateBy);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->skipped);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->total);
    }
    else
    {
        return (RK_FALSE);
    }

    kTraceFramePutU16_(framePtr, 6U, offset + 2U);
    checksum = kTraceFrameChecksum_(framePtr, offset);
    offset = kTraceFramePutU16_(framePtr, offset, checksum);
    *lenPtr = offset;
    return (RK_TRUE);
}
static void emit(RK_TRACE_OVERFLOW_INFO *info) {
    BYTE bytes[64];
    UINT size;
    if (!kTraceOverflowFrameBuild_(info, bytes, &size)) return;
    fwrite(bytes, 1, size, stdout);
}
int main(void) {
    RK_TRACE_OVERFLOW_INFO info;
    memset(&info, 0, sizeof(info));
    info.kind = RK_TRACE_OVERFLOW_OBJECT;
    info.sequence = 40;
    info.objID = 0xD00FFF04;
    info.subjectPtr = (VOID const *)(uintptr_t)0x20001234;
    memcpy(info.name, "drive", 6);
    info.objectRecord.tick = 100;
    info.objectRecord.actorCycle = 5;
    info.objectRecord.value = 3;
    info.objectRecord.result = -7;
    info.objectRecord.op = 15;
    info.objectRecord.actorPid = 2;
    emit(&info);
    memset(&info, 0, sizeof(info));
    info.kind = RK_TRACE_OVERFLOW_TASK_PRIO;
    info.sequence = 41;
    info.dropped = 2;
    info.subjectPtr = (VOID const *)(uintptr_t)0x20002234;
    memcpy(info.name, "Server", 7);
    info.tid = 2;
    info.prioRecord.tick = 101;
    info.prioRecord.actorCycle = 2;
    info.prioRecord.actorPid = 1;
    info.prioRecord.oldPriority = 12;
    info.prioRecord.newPriority = 3;
    info.prioRecord.nominalPriority = 12;
    emit(&info);
    memset(&info, 0, sizeof(info));
    info.kind = RK_TRACE_OVERFLOW_TASK_OVERRUN;
    info.sequence = 43;
    info.subjectPtr = (VOID const *)(uintptr_t)0x20002234;
    memcpy(info.name, "Server", 7);
    info.overrunRecord.tick = 200;
    info.overrunRecord.actorCycle = 6;
    info.overrunRecord.actorPid = 2;
    info.overrunRecord.overrunKind = 1;
    info.overrunRecord.period = 10;
    info.overrunRecord.lateBy = 3;
    info.overrunRecord.skipped = 2;
    info.overrunRecord.total = 7;
    emit(&info);
    return 0;
}
