/* SPDX-License-Identifier: Apache-2.0 */
/* Standalone diagnostic. Define RK_REPRO_ORIGINAL only to exercise the
 * original undefined accesses. This file is never linked into RK0. */
#include <stdio.h>
#include <string.h>

typedef unsigned long ULONG;
typedef unsigned char BYTE;
typedef struct
{
    unsigned int objID;
} Object;

static ULONG words[1];
static BYTE target;

/* A word read after storing the free-list link must see the copied bytes. */
static __attribute__((noinline)) ULONG Link_(ULONG *wordPtr, void *blockPtr)
{
    *wordPtr = 0UL;
#ifdef RK_REPRO_ORIGINAL
    *(void **)blockPtr = &target;
#else
    BYTE *nextPtr = &target;
    memcpy(blockPtr, &nextPtr, sizeof(nextPtr));
#endif
    return (*wordPtr);
}

/* The first field of an RK0 object has type UINT. */
static __attribute__((noinline)) unsigned int ObjectID_(Object *objPtr,
                                                         void *blockPtr)
{
    objPtr->objID = 1U;
#ifdef RK_REPRO_ORIGINAL
    *(ULONG *)blockPtr = 0UL;
#else
    memset(blockPtr, 0, sizeof(*objPtr));
#endif
    return (objPtr->objID);
}

int main(void)
{
    BYTE *nextPtr = &target;
    ULONG expected;
    if (sizeof(expected) != sizeof(nextPtr) || sizeof(Object) > sizeof(words))
    {
        return (2);
    }
    memcpy(&expected, &nextPtr, sizeof(expected));
    ULONG const link = Link_(words, words);
#ifdef RK_REPRO_ORIGINAL
    unsigned int const id = ObjectID_((Object *)(void *)words, words);
#else
    Object objects[1];
    unsigned int const id = ObjectID_(objects, objects);
#endif
    printf("link %s, objID %u (expected 0)\n", link == expected ? "match" : "mismatch", id);
    return (link != expected || id != 0U);
}
