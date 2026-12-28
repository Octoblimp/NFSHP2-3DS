// What acidsys.c and texturepack.c call outside the textures' lookups, for
// afxtextures_test.c: none of it runs but bMalloc, bFree and the hash.

#include <stdint.h>
#include <stdlib.h>

#include "bmem.h"
#include "bslotpool.h"
#include "bticker.h"
#include "camera.h"
#include "eview.h"
#include "eviewmatrix.h"
#include "eframe.h"
#include "esolid.h"
#include "realtime.h"
#include "texturepack.h"

BSlotPool* bNewSlotPool(int slotSize, int numSlots, const char* name,
                        int memoryPool)
{
    (void)slotSize;
    (void)numSlots;
    (void)name;
    (void)memoryPool;
    return NULL;
}

void bDeleteSlotPool(BSlotPool* pool)
{
    (void)pool;
}

void* bSlotOMalloc(BSlotPool* pool)
{
    (void)pool;
    return NULL;
}

void* bSlotMalloc(BSlotPool* pool)
{
    (void)pool;
    return NULL;
}

long particle_cuts_frees;

void bSlotFree(BSlotPool* pool, void* slot)
{
    particle_cuts_frees++;
    (void)pool;
    (void)slot;
}

int bIsSlotPoolFull(const BSlotPool* pool)
{
    (void)pool;
    return 0;
}

uint32_t bGetTicker(void)
{
    return 0;
}

float bGetTickerDifference(uint32_t from, uint32_t to)
{
    (void)from;
    (void)to;
    return 0.0f;
}

eView *eGetView(int32_t id)
{
    static eView none;          // no camera, so no interest point moves

    (void)id;
    return &none;
}

// The field of view in some measure; the packets only multiply by it.
float CalculateH(uint16_t fov)
{
    return 100.0f + (float)fov / 64.0f;
}

uint8_t *CurrentBufferPos;
uint8_t *CurrentBufferEnd;
int32_t  FrameMallocFailed;
uint32_t FrameMallocFailAmount;
int32_t  eDirtyTextures;
int32_t  RealTimeFrames;
int32_t  WorldTimeFrames;

void *bMalloc(int size, const char *name, int flags, int pool)
{
    (void)name;
    (void)flags;
    (void)pool;
    return calloc(1, (size_t)size);
}

void bFree(void *p)
{
    free(p);
}
