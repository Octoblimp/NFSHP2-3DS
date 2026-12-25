// What acidsys.c calls outside the particles' drawing, for
// particle_cuts_test.c: nothing here runs but the clock and CalculateH.

#include <stdint.h>

#include "bslotpool.h"
#include "bticker.h"
#include "camera.h"
#include "eview.h"
#include "eviewmatrix.h"
#include "texturepack.h"

TextureInfo *GetTextureInfo(uint32_t hash, int use_default,
                            int include_unloaded)
{
    (void)hash;
    (void)use_default;
    (void)include_unloaded;
    return NULL;
}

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
