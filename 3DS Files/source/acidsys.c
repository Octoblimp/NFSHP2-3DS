// acidsys -- AcidFXE.obj's effect system, its data half. See acidsys.h.

#include "acidsys.h"

#include <math.h>
#include <string.h>

#include "acidfx.h"
#include "bchunk.h"
#include "bmath.h"
#include "bticker.h"
#include "camera.h"
#include "car.h"
#include "eefpu.h"
#include "eframe.h"
#include "emath.h"
#include "eview.h"
#include "eviewmatrix.h"
#include "texturepack.h"

int32_t (*gAcidGameFlowStateFn)(void);
void (*gEAttachDirectDataFn)(void *tex, float z, void *data, uint16_t qwc);

BSlotPool       *AcidParticleSlotPool;
BSlotPool       *AcidActiveGroupSlotPool;
BSlotPool       *AcidEmitterSlotPool;
int32_t          NumAcidEmitters;
bNode            EmitterDataList = { &EmitterDataList, &EmitterDataList };
uint32_t         AcidRandomSeed = 0x23985727u;
AcidEffectSystem FrameEffects;
AcidEffectSystem WorldEffects;
int32_t          acidz = 4;

// ---------------------------------------------------------------- helpers

static void add_tail(bNode *list, bNode *n)
{
    bNode *tail = list->prev;

    tail->next = n;
    list->prev = n;
    n->next = list;
    n->prev = tail;
}

static void add_head(bNode *list, bNode *n)
{
    bNode *head = list->next;

    list->next = n;
    head->prev = n;
    n->next = head;
    n->prev = list;
}

static void unlink_node(bNode *n)
{
    bNode *next = n->next;
    bNode *prev = n->prev;

    prev->next = next;
    next->prev = prev;
}

// The xorshift AddAutoEmitter steps both seeds with, inline there.
static uint32_t acid_xorshift(uint32_t x)
{
    x ^= x << 17;
    x ^= x >> 13;
    x ^= x << 5;
    return x;
}

// A seed's low 31 bits as a fraction, [0, 1].
static float acid_unit(uint32_t x)
{
    return (float)(int32_t)(x & 0x7fffffffu) * 0x1p-31f;
}

// The seed stepped and its fraction, as TriggerEmitter draws each number.
static float acid_next(uint32_t *seed)
{
    *seed = acid_xorshift(*seed);
    return acid_unit(*seed);
}

// A fraction across a spread of `full` degrees about zero, as a BAM: the
// listing scales the degrees by 65536 and divides the int by 360.
static uint16_t spread_bam(float u, float full, float half)
{
    return (uint16_t)(ee_trunc_w((u * full - half) * 65536.0f) / 360);
}

// bStrNCpy, 0x002535a0: up to n bytes, stopping after the terminator.
static void b_strncpy(char *dst, const char *src, int32_t n)
{
    int32_t i;

    for (i = 0; i < n; i++) {
        dst[i] = src[i];
        if (src[i] == '\0')
            break;
    }
}

// A pack's header, at the chunk's payload rounded up to 16.
static uint8_t *pack_header(uint8_t *chunk)
{
    return (uint8_t *)(((uintptr_t)chunk + 23u) & ~(uintptr_t)15u);
}

// ------------------------------------------------------------- the object

void acid_static_init(void)
{
    EmitterDataList.prev = &EmitterDataList;
    EmitterDataList.next = &EmitterDataList;
    acid_system_construct(&FrameEffects);
    acid_system_construct(&WorldEffects);
}

void afx_init(void)
{
    AcidParticleSlotPool = bNewSlotPool((int)sizeof(AcidParticle), 1000,
                                        "AcidParticleSlotPool", 16);
    AcidActiveGroupSlotPool = bNewSlotPool((int)sizeof(AcidActiveGroup), 400,
                                           "AcidActiveGroupSlotPool", 16);
    AcidEmitterSlotPool = bNewSlotPool((int)sizeof(AcidEmitter), 600,
                                       "AcidEmitterSlotPool", 16);
    AcidParticleSlotPool->flags &= ~BSP_OVERFLOW_IF_FULL;
    AcidParticleSlotPool->flags &= ~BSP_ZERO_ALLOCATED_MEMORY;
    AcidActiveGroupSlotPool->flags &= ~BSP_OVERFLOW_IF_FULL;
    AcidActiveGroupSlotPool->flags &= ~BSP_ZERO_ALLOCATED_MEMORY;
}

void afx_close(void)
{
    acid_system_kill_all_active_effects(&FrameEffects);
    acid_system_kill_all_active_effects(&WorldEffects);
    bDeleteSlotPool(AcidParticleSlotPool);
    bDeleteSlotPool(AcidActiveGroupSlotPool);
    AcidParticleSlotPool = NULL;
    AcidActiveGroupSlotPool = NULL;
}

int loader_acid_fx(uint8_t *chunk)
{
    uint32_t type = bchunk_u32(chunk);
    uint8_t *h;
    uint32_t n;

    if (type == ACID_CHUNK_A || type == ACID_CHUNK_B)
        return 1;
    if (type == ACID_CHUNK_DATAS) {
        AcidEmitterData *d;

        h = pack_header(chunk);
        if (*(int32_t *)(h + 8) != ACID_DATAS_VERSION)
            return 1;
        n = *(uint32_t *)(h + 12);
        d = (AcidEmitterData *)(h + 16);
        for (; n != 0; n--, d++)
            afx_add_emitter_data(d);
        return 1;
    }
    if (type == ACID_CHUNK_EMITTERS) {
        AcidEmitter *e;

        h = pack_header(chunk);
        if (*(int32_t *)(h + 8) != ACID_EMITTERS_VERSION)
            return 1;
        n = *(uint32_t *)(h + 12);
        e = (AcidEmitter *)(h + 16);
        for (; n != 0; n--, e++) {
            acid_emitter_set_emitter_data_hash(e, e->EmitterDataNameHash);
            acid_system_add_auto_emitter(&WorldEffects, e);
        }
        return 1;
    }
    return 0;
}

int unloader_acid_fx(uint8_t *chunk)
{
    uint32_t type = bchunk_u32(chunk);
    uint8_t *h;
    uint32_t n;

    if (type == ACID_CHUNK_A || type == ACID_CHUNK_B)
        return 1;
    if (type == ACID_CHUNK_DATAS) {
        AcidEmitterData *d;

        h = pack_header(chunk);
        if (*(int32_t *)(h + 8) != ACID_DATAS_VERSION)
            return 1;
        n = *(uint32_t *)(h + 12);
        d = (AcidEmitterData *)(h + 16);
        for (; n != 0; n--, d++)
            afx_remove_emitter_data(d);
        return 1;
    }
    if (type == ACID_CHUNK_EMITTERS) {
        AcidEmitter *e;

        h = pack_header(chunk);
        if (*(int32_t *)(h + 8) != ACID_EMITTERS_VERSION)
            return 1;
        n = *(uint32_t *)(h + 12);
        e = (AcidEmitter *)(h + 16);
        for (; n != 0; n--, e++)
            acid_system_remove_auto_emitter(&WorldEffects, e);
        return 1;
    }
    return 0;
}

void afx_track_loader(void)
{
}

void afx_track_unloader(void)
{
}

void afx_update_textures(void)
{
    bNode *n;

    for (n = EmitterDataList.next; n != &EmitterDataList; n = n->next) {
        AcidEmitterData *d = (AcidEmitterData *)n;
        TextureInfo *t = (TextureInfo *)d->Texture;

        if (t == NULL || t->NameHash != d->TextureNameHash)
            d->Texture = GetTextureInfo(d->TextureNameHash, 0, 0);
    }
}

void afx_forget_textures(const TextureInfo *table, int32_t num)
{
    uintptr_t lo = (uintptr_t)table;
    uintptr_t hi = lo + (uintptr_t)(num > 0 ? num : 0) * sizeof *table;
    bNode *n;

    for (n = EmitterDataList.next; n != &EmitterDataList; n = n->next) {
        AcidEmitterData *d = (AcidEmitterData *)n;

        if ((uintptr_t)d->Texture >= lo && (uintptr_t)d->Texture < hi)
            d->Texture = NULL;
    }
}

void afx_add_emitter_data(AcidEmitterData *d)
{
    add_tail(&EmitterDataList, &d->Node);
}

void afx_remove_emitter_data(AcidEmitterData *d)
{
    unlink_node(&d->Node);
}

AcidEmitterData *afx_get_emitter_data(uint32_t name_hash, uint32_t group_hash,
                                      AcidEmitterData *after)
{
    bNode *n;

    if (name_hash == 0 && group_hash == 0)
        return NULL;
    n = after != NULL ? after->Node.next : EmitterDataList.next;
    for (; n != &EmitterDataList; n = n->next) {
        AcidEmitterData *d = (AcidEmitterData *)n;

        if (name_hash == 0) {
            if (d->GroupNameHash == group_hash)
                return d;
        } else if (group_hash == 0) {
            if (d->NameHash == name_hash)
                return d;
        } else if (d->NameHash == name_hash
                   && d->GroupNameHash == group_hash) {
            return d;
        }
    }
    return NULL;
}

AcidEmitter *afx_get_emitter(uint32_t name_hash, uint32_t group_hash,
                             AcidEmitter *after)
{
    bNode *list = &WorldEffects.AutoEmitterList;
    bNode *n;

    if (name_hash == 0 && group_hash == 0)
        return NULL;
    n = after != NULL ? after->Node.next : list->next;
    for (; n != list; n = n->next) {
        AcidEmitter *e = (AcidEmitter *)n;
        AcidEmitterData *d = e->EmitterData;

        if (name_hash != 0) {
            if (group_hash == 0) {
                if (d != NULL && d->NameHash == name_hash)
                    return e;
                continue;
            }
            if (e->NameHash != name_hash)
                continue;
        }
        if (d != NULL && d->GroupNameHash == group_hash)
            return e;
    }
    return NULL;
}

AcidEmitter *afx_copy_emitter(const AcidEmitter *src)
{
    AcidEmitter *e = (AcidEmitter *)bSlotOMalloc(AcidEmitterSlotPool);

    if (e != NULL)
        memset(&e->NameHash, 0, sizeof *e - offsetof(AcidEmitter, NameHash));
    NumAcidEmitters++;
    if (e == NULL)
        return NULL;
    e->NameHash = bchunk_hash(src->Name);
    b_strncpy(e->Name, src->Name, 63);
    e->Name[63] = '\0';
    acid_emitter_set_emitter_data(e, src->EmitterData);
    e->LocalWorld = src->LocalWorld;
    return e;
}

void afx_get_emitters(bNode *list, uint32_t group_hash)
{
    AcidEmitter *e = NULL;

    while ((e = afx_get_emitter(0, group_hash, e)) != NULL) {
        AcidEmitter *c = afx_copy_emitter(e);

        if (c != NULL)
            add_tail(list, &c->Node);
    }
}

void afx_delete_emitters(bNode *list)
{
    while (list->next != list) {
        bNode *n = list->next;

        unlink_node(n);
        acid_emitter_delete((AcidEmitter *)n, 3);
    }
}

int32_t acid_emitter_set_emitter_data(AcidEmitter *e, AcidEmitterData *d)
{
    if (d == NULL)
        return 0;
    e->EmitterData = d;
    return 1;
}

int32_t acid_emitter_set_emitter_data_hash(AcidEmitter *e, uint32_t hash)
{
    return acid_emitter_set_emitter_data(e,
                                         afx_get_emitter_data(hash, 0, NULL));
}

void acid_emitter_delete(AcidEmitter *e, int32_t flags)
{
    NumAcidEmitters--;
    if (flags & 1)
        bSlotFree(AcidEmitterSlotPool, e);
}

void acid_active_group_delete(AcidActiveGroup *g, int32_t flags)
{
    g->Emitter = NULL;
    g->EmitterData = NULL;
    while (g->ParticleList.next != &g->ParticleList) {
        bNode *p = g->ParticleList.next;

        unlink_node(p);
        bSlotFree(AcidParticleSlotPool, p);
    }
    if (flags & 1)
        bSlotFree(AcidActiveGroupSlotPool, g);
}

// ------------------------------------------------------------- the system

void acid_system_construct(AcidEffectSystem *s)
{
    s->ActiveGroupList.next = &s->ActiveGroupList;
    s->ActiveGroupList.prev = &s->ActiveGroupList;
    s->AutoEmitterList.next = &s->AutoEmitterList;
    s->AutoEmitterList.prev = &s->AutoEmitterList;
    s->CurrentEmitter = NULL;
    s->SelectEmitterIndex = 0;
    s->DebugStats = 0;
    s->CreateEmitterMaxScript = 0;
    s->pad = 0;
    s->PrintEmitterList = 0;
    s->PrintNearbyEmitters = 0;
    s->OnlyShowCurrentEmitter = 0;
    s->NumAutoEmitters = 0;
    s->NumVisibleParticles = 0;
    s->RenderTime = 0.0f;
    s->UpdateTime = 0.0f;
}

void acid_system_tweaker_check(AcidEffectSystem *s)
{
    (void)s;
}

void acid_system_add_auto_emitter(AcidEffectSystem *s, AcidEmitter *e)
{
    if (e->RandomSeed == 0) {
        AcidRandomSeed = acid_xorshift(AcidRandomSeed);
        e->RandomSeed = (uint32_t)ee_trunc_w(acid_unit(AcidRandomSeed)
                                             * 2147483648.0f);
    }
    if (e->EmitterData == NULL || e->State == ACID_DISABLED) {
        e->State = ACID_DISABLED;
        add_tail(&s->AutoEmitterList, &e->Node);
    } else if ((uint32_t)e->State < 2) {
        const AcidEmitterData *d = e->EmitterData;
        float cycle, var;

        if (e->State != ACID_OFF) {
            cycle = d->OnCycle;
            var = d->OnCycleVariance;
        } else {
            cycle = d->OffCycle;
            var = d->OffCycleVariance;
        }
        if (cycle != 0.0f) {
            float w = var * cycle;

            e->RandomSeed = acid_xorshift(e->RandomSeed);
            cycle = cycle - w;
            cycle = cycle + acid_unit(e->RandomSeed) * w;
        }
        add_head(&s->AutoEmitterList, &e->Node);
        e->RemainingCycleTime = cycle;
        e->EmissionCountdown = 0.0f;
    } else {
        if (e->State != ACID_LIBRARY)
            e->State = ACID_DISABLED;
        add_tail(&s->AutoEmitterList, &e->Node);
    }
    s->NumAutoEmitters++;
}

void acid_system_remove_auto_emitter(AcidEffectSystem *s, AcidEmitter *e)
{
    unlink_node(&e->Node);
    s->NumAutoEmitters--;
}

void acid_system_kill_all_active_effects(AcidEffectSystem *s)
{
    while (s->ActiveGroupList.next != &s->ActiveGroupList) {
        bNode *g = s->ActiveGroupList.next;

        unlink_node(g);
        acid_active_group_delete((AcidActiveGroup *)g, 3);
    }
}

// ------------------------------------------------------------ the particles

// AcidParticle's deleting destructor (0x0012a348): bNode's destructor,
// which does nothing, then with bit 0 of `flags` the slot to the pool.
static void acid_particle_delete(AcidParticle *p, int32_t flags)
{
    if (flags & 1)
        bSlotFree(AcidParticleSlotPool, p);
}

void acid_system_update_interest_points(AcidEffectSystem *s)
{
    static const int32_t kViews[3] = {
        EVIEW_ID_PLAYER1, EVIEW_ID_PLAYER2, EVIEW_ID_FRONTEND
    };
    int i;

    for (i = 0; i < 3; i++) {
        const Camera *c = eGetView(kViews[i])->pCamera;

        if (c != NULL)
            memcpy(&s->InterestPoints[i], &c->CurrentKey.Position,
                   sizeof s->InterestPoints[i]);
    }
}

// The listing keeps the direction on its stack and writes only x, y and z
// of it on the disc's path, so w is the last eMulVector's, and before the
// first one whatever the stack held. The port starts it at 0, as the
// cross-check's model does, and carries it from particle to particle. It
// reaches x, y and z only as 0 * w, and so only through w's sign or an
// infinity.
void acid_system_trigger_emitter(AcidEffectSystem *s, AcidEmitter *e,
                                 float time_step, void *car)
{
    const AcidEmitterData *d = e->EmitterData;
    AcidActiveGroup *g;
    float ets, ec;
    int close_enough = 0, i;

    if (d == NULL)
        return;
    for (i = 0; i < 3; i++) {
        float dx = e->LocalWorld.v3.x - s->InterestPoints[i].x;
        float dy = e->LocalWorld.v3.y - s->InterestPoints[i].y;
        float dz = e->LocalWorld.v3.z - s->InterestPoints[i].z;

        if (sqrtf(dx * dx + dy * dy + dz * dz) < d->FarClip) {
            close_enough = 1;
            break;
        }
    }
    if (e->RandomSeed == 0) {
        AcidRandomSeed = acid_xorshift(AcidRandomSeed);
        e->RandomSeed = (uint32_t)ee_trunc_w(acid_unit(AcidRandomSeed)
                                             * 2147483648.0f);
    }
    if (!close_enough)
        return;
    if (e->State != ACID_ON && !(time_step < 0.0f))
        return;

    ets = time_step;
    if (0.0f <= time_step) {
        if (e->RemainingCycleTime != 0.0f && e->RemainingCycleTime < ets)
            ets = e->RemainingCycleTime;
    } else {
        ets = -time_step;
    }
    ec = e->EmissionCountdown;
    if (ec < ets) {
        g = e->LastActiveGroup;
        if ((g == NULL || g->Emitter != e || g->pCar != car)
            && !bIsSlotPoolFull(AcidActiveGroupSlotPool)) {
            g = (AcidActiveGroup *)bSlotMalloc(AcidActiveGroupSlotPool);
            g->ParticleList.next = &g->ParticleList;
            g->ParticleList.prev = &g->ParticleList;
            g->pCar = car;
            add_tail(&s->ActiveGroupList, &g->Node);
            g->EmitterData = e->EmitterData;
            g->Emitter = e;
            e->LastActiveGroup = g;
        }
        if (g != NULL) {
            bMatrix4 local_world = e->LocalWorld;
            bMatrix4 local_orientation = e->LocalWorld;
            bMatrix4 rot;
            bVector4 pdir, ppos;
            float num_anim_frames = 1.0f;
            float angle_range = d->InitialAngleRange * 182.04445f; // gp-32104
            float angle = -angle_range * 0.5f;
            float npv = d->NumParticlesVariance * d->NumParticles;
            float spv = d->SpeedVariance * d->Speed;
            float miv = d->MotionInheritVariance * d->MotionInherit;
            float lv = d->LifeVariance * d->Life;
            float full = d->SpreadAngle, half = full * 0.5f;
            float np = d->NumParticles - npv;
            float speed = d->Speed - spv;
            float life = d->Life - lv;
            float mi = d->MotionInherit - miv;
            uint32_t seed = e->RandomSeed;

            local_orientation.v3.x = 0.0f;
            local_orientation.v3.y = 0.0f;
            local_orientation.v3.z = 0.0f;
            local_orientation.v3.w = 1.0f;
            if (d->RandomStartFrame)
                num_anim_frames = (float)(int32_t)(
                    ((uint32_t)1 << ((int8_t)d->ContactSheetW & 31))
                    << ((int8_t)d->ContactSheetH & 31));
            pdir.w = 0.0f;

            while (ec <= ets) {
                float u, px, py, pz, plife, fangle, pspeed, inherit;
                uint32_t anim_frame, pangle;

                ets -= ec;
                if (d->SpreadAsDisc) {
                    uint16_t yaw = spread_bam(acid_next(&seed), full, half);
                    uint16_t spin = spread_bam(acid_next(&seed), 360.0f,
                                               180.0f);

                    pdir.x = bCosBam(spin);
                    pdir.y = bSinBam(spin);
                    pdir.z = 0.0f;
                    eRotateY(&rot, &eMathIdentityMatrix, yaw);
                    eMulVector4(&pdir, &rot, &pdir);
                    eMulVector4(&pdir, &local_orientation, &pdir);
                } else {
                    uint16_t ax = spread_bam(acid_next(&seed), full, half);
                    uint16_t ay = spread_bam(acid_next(&seed), full, half);
                    uint16_t az = spread_bam(acid_next(&seed), full, half);

                    eRotateX(&rot, &eMathIdentityMatrix, ax);
                    eRotateY(&rot, &rot, ay);
                    eRotateZ(&rot, &rot, az);
                    eMulVector4(&pdir, &rot, &local_world.v2);
                }

                u = acid_next(&seed);
                ppos.x = d->VolumeCenter.x
                       + (u * d->VolumeExtent.x - d->VolumeExtent.x * 0.5f);
                u = acid_next(&seed);
                ppos.y = d->VolumeCenter.y
                       + (u * d->VolumeExtent.y - d->VolumeExtent.y * 0.5f);
                u = acid_next(&seed);
                ppos.z = d->VolumeCenter.z
                       + (u * d->VolumeExtent.z - d->VolumeExtent.z * 0.5f);
                ppos.w = 1.0f;
                eMulVector4(&ppos, &local_world, &ppos);
                px = ppos.x;
                py = ppos.y;
                pz = ppos.z;

                anim_frame = (uint32_t)ee_trunc_w(acid_next(&seed)
                                                  * num_anim_frames) & 0xffu;
                plife = life + acid_next(&seed) * lv;
                fangle = angle + acid_next(&seed) * angle_range;
                pspeed = speed + acid_next(&seed) * spv;
                inherit = 0.0f;
                if (mi != 0.0f) {
                    inherit = mi + acid_next(&seed) * miv;
                    if (inherit < 0.0f)
                        inherit = 0.0f;
                    if (!(inherit < 1.0f))
                        inherit = 1.0f;
                    if (!d->MotionLive) {
                        // The velocity and its length, then the direction
                        // scaled by vrsqrt's 1 / sqrt.
                        float vx = pspeed * pdir.x
                                 + inherit * e->InheritVelocity.x;
                        float vy = pspeed * pdir.y
                                 + inherit * e->InheritVelocity.y;
                        float vz = pspeed * pdir.z
                                 + inherit * e->InheritVelocity.z;
                        float len2 = vx * vx + vy * vy + vz * vz;
                        float q;

                        pspeed = sqrtf(len2);
                        q = 1.0f / sqrtf(len2);
                        pdir.x = vx * q;
                        pdir.y = vy * q;
                        pdir.z = vz * q;
                    }
                }
                pangle = (uint32_t)ee_trunc_w(fangle) & 0xfffeu;
                if (d->RandomRotationDirection)
                    pangle |= seed & 1u;
                if (60.0f < plife)
                    plife = 60.0f;

                if (e->DontEmit == 0
                    && !bIsSlotPoolFull(AcidParticleSlotPool)) {
                    AcidParticle *p =
                        (AcidParticle *)bSlotMalloc(AcidParticleSlotPool);
                    float sp = pspeed * 128.0f;

                    if (!(sp < 65535.0f))           // gp-32100
                        sp = 65535.0f;
                    p->Frame = (uint8_t)anim_frame;
                    p->VZ = (int8_t)ee_trunc_w(pdir.z * 127.0f);
                    p->Inherit = (uint8_t)ee_trunc_w(inherit * 255.0f);
                    p->VX = (int8_t)ee_trunc_w(pdir.x * 127.0f);
                    p->VY = (int8_t)ee_trunc_w(pdir.y * 127.0f);
                    p->Speed = (uint16_t)ee_trunc_w(sp);
                    p->Life = (uint16_t)ee_trunc_w(plife * 1024.0f);
                    p->Angle = (int16_t)pangle;
                    p->X = px;
                    p->Y = py;
                    p->Z = pz;
                    add_tail(&g->ParticleList, &p->Node);
                }

                ec = 1.0f / (np + acid_next(&seed) * npv);
                if (240.0f < ec)
                    ec = 240.0f;
                if (ec < 0.0f)
                    ec = 0.0f;
            }
            e->RandomSeed = seed;
            if (g->ParticleList.next == &g->ParticleList) {
                unlink_node(&g->Node);
                acid_active_group_delete(g, 3);
            }
        }
    }
    e->EmissionCountdown = 0.0f <= time_step ? ec - ets : 0.0f;
}

// n / d for n of 0..65535, by acid_reciprocal(d), d of 2..65535: the ARM11
// has no divide, and a particle with a moving picture takes two a step. The
// reciprocal is over 2^32 / d by at most 1, and n of that is under 1 / d.
static uint32_t acid_reciprocal(uint32_t d)
{
    return 0xffffffffu / d + 1u;
}

static inline int32_t acid_quotient(int32_t n, uint32_t reciprocal)
{
    return (int32_t)(((uint64_t)(uint32_t)n * reciprocal) >> 32);
}

// ctrl's columns 2 and 3 are never written: the listing hands
// hermite_basis whatever its stack held there. The port zeroes them, as
// the cross-check's model does. RenderEffects copies the whole of
// ExtraBasis; which of its columns it uses is SC-3c's to say.
//
// A particle's sums are the listing's, in an order the VFP11 can overlap
// (docs/formats/draw-cuts.md): tools/particle_cuts_check.py holds them to the
// plain ones. Its lanes' signs are read off VX, VY and VZ, which give the
// products theirs, except that at no speed they are all zeros.
void acid_system_do_time_step(AcidEffectSystem *s, float dt)
{
    uint32_t start = bGetStatTicker();
    int32_t lifestep = ee_trunc_w(dt * 1024.0f);
    int32_t found = 0;
    bNode *n, *next;

    acid_system_update_interest_points(s);
    for (n = s->AutoEmitterList.next; n != &s->AutoEmitterList; n = next) {
        AcidEmitter *e = (AcidEmitter *)n;
        int32_t st = e->State;
        float rct;

        next = n->next;
        if (st == ACID_ON)
            acid_system_trigger_emitter(s, e, dt, NULL);
        else if (st != ACID_OFF)
            found = 1;
        rct = e->RemainingCycleTime;
        if (rct != 0.0f && (uint32_t)st < 2) {
            rct -= dt;
            if (!(rct <= 0.0f)) {
                e->RemainingCycleTime = rct;
            } else {
                const AcidEmitterData *d = e->EmitterData;
                float cycle, var;

                if (st == ACID_OFF) {
                    var = d->OnCycleVariance;
                    st = ACID_ON;
                    cycle = d->OnCycle;
                } else {
                    var = d->OffCycleVariance;
                    st = ACID_OFF;
                    cycle = d->OffCycle;
                }
                if (cycle != 0.0f) {
                    float w = var * cycle;

                    e->RandomSeed = acid_xorshift(e->RandomSeed);
                    cycle = cycle - w;
                    cycle = cycle + acid_unit(e->RandomSeed) * w;
                    cycle = cycle + rct;
                }
                e->State = st;
                e->RemainingCycleTime = cycle;
                e->EmissionCountdown = 0.0f;
            }
        }
        if (found)
            break;
    }

    if (gAcidGameFlowStateFn != NULL && gAcidGameFlowStateFn() == 3) {
        bMatrix4 ctrl;

        memset(&ctrl, 0, sizeof ctrl);
        for (n = EmitterDataList.next; n != &EmitterDataList; n = n->next) {
            AcidEmitterData *d = (AcidEmitterData *)n;
            float k0 = d->KeyPositions.x * 0.33333334f;     // gp-32096
            float k1 = d->KeyPositions.y * 0.33333334f;
            float k2 = d->KeyPositions.z * 0.33333334f;
            float k3 = d->KeyPositions.w * 0.33333334f;

            ctrl.v0.x = d->Size.x;
            ctrl.v1.x = d->Size.y;
            ctrl.v2.x = d->Size.z;
            ctrl.v3.x = d->Size.w;
            ctrl.v0.y = d->RelativeAngle.x * 182.04445f;    // gp-32092
            ctrl.v1.y = d->RelativeAngle.y * 182.04445f;
            ctrl.v2.y = d->RelativeAngle.z * 182.04445f;
            ctrl.v3.y = d->RelativeAngle.w * 182.04445f;
            hermite_basis(&d->ColourBasis, &d->ColourMatrix, k0, k1, k2, k3);
            hermite_basis(&d->ExtraBasis, &ctrl, k0, k1, k2, k3);
        }
    }

    for (n = s->ActiveGroupList.next; n != &s->ActiveGroupList; n = next) {
        AcidActiveGroup *g = (AcidActiveGroup *)n;
        const AcidEmitterData *d = g->EmitterData;
        int32_t mask = (int32_t)((((uint32_t)1 << ((int8_t)d->ContactSheetW
                                                   & 31))
                                  << ((int8_t)d->ContactSheetH & 31)) - 1u);
        int32_t fpsd = 0;
        float cvx = 0.0f, cvy = 0.0f, cvz = 0.0f;
        const float grav = -d->Gravity, drag = d->Drag, back = -drag;
        const int live = d->MotionLive;
        uint32_t recip = 0;
        bNode *pn, *pnext;

        next = n->next;
        if ((int8_t)d->AnimFPS != 0)
            fpsd = ee_trunc_w(1.0f / (float)(int8_t)d->AnimFPS * 1024.0f);
        // A life still running is 1..32767, and was unless the step is back.
        if (fpsd > 1 && lifestep >= 0)
            recip = acid_reciprocal((uint32_t)fpsd);
        if (d->MotionLive && g->pCar != NULL && 0.0f < d->MotionInherit) {
            const Car *c = (const Car *)g->pCar;

            cvx = dt * c->State.Velocity.x;
            cvz = dt * c->State.Velocity.z;
            cvy = dt * c->State.Velocity.y;
        }
        for (pn = g->ParticleList.next; pn != &g->ParticleList; pn = pnext) {
            AcidParticle *p = (AcidParticle *)pn;
            int32_t old = (int16_t)p->Life;
            int32_t nl = old - lifestep;
            int32_t bx, by, bz, speed;
            uint32_t frame;
            float spd, vx, vy, vz, dx, dy, dz, x, y, z, len, inv;

            pnext = pn->next;
            __builtin_prefetch(pnext);
            if (nl <= 0) {
                unlink_node(pn);
                acid_particle_delete(p, 3);
                continue;
            }
            frame = p->Frame;
            if (recip != 0)
                frame = (frame + (uint32_t)(acid_quotient(old, recip)
                                            - acid_quotient(nl, recip)))
                      & (uint32_t)mask;
            else if (fpsd != 0)
                frame = (uint32_t)(int32_t)((int32_t)frame + old / fpsd
                                            - nl / fpsd) & (uint32_t)mask;
            speed = p->Speed;
            bx = p->VX;
            by = p->VY;
            bz = p->VZ;
            // gp-32088's 1 / 127; the 1 / 128 before it is exact.
            spd = (float)speed * (0.0078125f * (1.0f / 127.0f));
            vx = (float)bx * spd;
            vy = (float)by * spd;
            vz = (float)bz * spd;
            // Against the motion, and a zero's as a positive lane's.
            dx = bx < 0 && speed != 0 ? drag : back;
            dy = by < 0 && speed != 0 ? drag : back;
            dz = bz < 0 && speed != 0 ? drag : back;
            x = p->X;
            y = p->Y;
            z = p->Z;
            vx = vx + dx * (vx * vx) * dt;
            vy = vy + dy * (vy * vy) * dt;
            vz = vz + (grav + vz * (vz * dz)) * dt;
            x += vx * dt;
            y += vy * dt;
            z += vz * dt;
            if (live) {
                float inh = (float)p->Inherit * (1.0f / 255.0f);   // gp-32084

                x += cvx * inh;
                y += cvy * inh;
                z += cvz * inh;
            }
            len = sqrtf(vx * vx + vy * vy + vz * vz);
            p->Frame = (uint8_t)frame;
            p->Life = (uint16_t)nl;
            p->X = x;
            p->Y = y;
            p->Z = z;
            inv = 1.0f / len;
            p->Speed = (uint16_t)ee_trunc_w(len * 128.0f);
            vx = vx * inv * 127.0f;
            vy = vy * inv * 127.0f;
            vz = vz * inv * 127.0f;
            p->VX = (int8_t)ee_trunc_w(vx);
            p->VY = (int8_t)ee_trunc_w(vy);
            p->VZ = (int8_t)ee_trunc_w(vz);
        }
        if (g->ParticleList.next == &g->ParticleList) {
            unlink_node(&g->Node);
            acid_active_group_delete(g, 3);
        }
    }
    s->UpdateTime = bGetTickerDifference(start, bGetStatTicker());
}

// ------------------------------------------------------------ the drawing

// A packet's word, whatever the frame's buffer holds there.
typedef uint32_t __attribute__((may_alias)) acid_word;

static uint32_t acid_bits(float f)
{
    uint32_t u;

    memcpy(&u, &f, sizeof u);
    return u;
}

// The words between p and end, as the listing's subu and sra count them.
static int32_t acid_words_left(const uint8_t *end, const uint8_t *p)
{
    return (int32_t)(end - p) >> 2;
}

// A lane of the colour, vmini'd to 255, vmax'd to 0 and vftoi0'd. The
// limits are tested on the float's bits: a negative's and a NaN's are both
// past the infinity's.
static uint32_t acid_byte(float c)
{
    uint32_t u = acid_bits(c);

    if (u > 0x7f800000u)
        return 0;
    if (u >= 0x437f0000u)                   // 255.0f
        return 255;
    return (uint32_t)ee_trunc_w(c);
}

// Whether |a| is over |w|, from their bits; no if either is a NaN.
static int acid_past(float a, float w)
{
    uint32_t ua = acid_bits(a) & 0x7fffffffu;

    return ua > (acid_bits(w) & 0x7fffffffu) && ua <= 0x7f800000u;
}

// eMulVector4's lanes for a w of 1, side by side: the ARM11's VFP takes an
// operation a cycle but some eight to finish one, so a sum on its own waits
// at every term. The terms are added in retail's order.
static inline void acid_transform(bVector4 *o, const bMatrix4 *m,
                                  float px, float py, float pz)
{
    float x = px * m->v0.x, y = px * m->v0.y;
    float z = px * m->v0.z, w = px * m->v0.w;

    x += py * m->v1.x;
    y += py * m->v1.y;
    z += py * m->v1.z;
    w += py * m->v1.w;
    x += pz * m->v2.x;
    y += pz * m->v2.y;
    z += pz * m->v2.z;
    w += pz * m->v2.w;
    o->x = x + m->v3.x;
    o->y = y + m->v3.y;
    o->z = z + m->v3.z;
    o->w = w + m->v3.w;
}

void acid_system_render_effects(AcidEffectSystem *s, struct eView *view)
{
    uint32_t start = bGetStatTicker();
    const bMatrix4 *wv, *wc, *ws;
    const Camera *cam;
    const void *not_car;
    const AcidEmitter *only;
    float h;
    int32_t total = 0;
    bNode *n, *next;

    if (view->ID == 1) {
        s->RenderTime = 0.0f;
        s->NumVisibleParticles = 0;
    }
    if (s->ActiveGroupList.next == &s->ActiveGroupList)
        return;
    wv = view->WorldViewMatrix;
    cam = view->pCamera;
    not_car = cam->CarNotToRender;
    wc = view->WorldClipMatrix;
    ws = view->WorldScreenMatrix;
    h = CalculateH(cam->CurrentKey.FieldOfView);
    only = (int8_t)s->OnlyShowCurrentEmitter != 0 ? s->CurrentEmitter : NULL;

    for (n = s->ActiveGroupList.next; n != &s->ActiveGroupList; n = next) {
        AcidActiveGroup *g = (AcidActiveGroup *)n;
        const AcidEmitterData *d = g->EmitterData;
        const Car *car = (const Car *)g->pCar;
        bMatrix4 cb, xb;
        float inv_life, max_size, far_clip, du, dv, depth_sum;
        const int32_t zshift = acidz & 31;
        int32_t sw, sh, count;
        uint32_t col_mask, row_mask;
        uint8_t *end, *pkt, *p;
        void *tex;
        bNode *pn, *pnext;

        next = n->next;
        if (car != NULL) {
            uint32_t bits = car->TheOverrideRenderingPosition.VisibleViewBits;

            if (((bits >> (view->ID & 31)) & 1u) == 0)
                continue;
            switch (d->CarPosition) {
            case 1:                         // FRONT_TIRES
            case 5:                         // TIRE_FL
            case 6:                         // TIRE_FR
                if (not_car == car && cam->RenderDash != 0)
                    continue;
                break;
            case 9:                         // ENGINE
            case 11:                        // WINDSHIELD
            case 26:                        // LICENSE_PLATE_REAR
                if (view->ID != 3 && not_car == car)
                    continue;
                break;
            case 10:                        // EXHAUST
                if (view->ID == 3 || not_car == car)
                    continue;
                break;
            default:
                break;
            }
        }
        inv_life = 1.0f / d->Life;
        tex = d->Texture;
        if (tex == NULL)
            continue;
        if (only != NULL && g->Emitter != only)
            continue;
        cb = d->ColourBasis;
        xb = d->ExtraBasis;
        max_size = d->MaxPixelSize;
        if (max_size == 0.0f)
            max_size = 512.0f;
        far_clip = d->FarClip;
        sh = (int8_t)d->ContactSheetH;
        sw = (int8_t)d->ContactSheetW;
        row_mask = ~(uint32_t)(~(uint64_t)0 << (sh & 63));
        col_mask = ~(uint32_t)(~(uint64_t)0 << (sw & 63));
        dv = 1.0f / (float)(int32_t)((uint32_t)1 << (sh & 31));
        du = 1.0f / (float)(int32_t)((uint32_t)1 << (sw & 31));
        end = CurrentBufferEnd;
        pkt = CurrentBufferPos;
        p = pkt + 16;
        depth_sum = 0.0f;
        count = 0;

        for (pn = g->ParticleList.next;
             pn != &g->ParticleList && acid_words_left(end, p) >= 33;
             pn = pnext) {
            const AcidParticle *pa = (const AcidParticle *)pn;
            bVector4 cl, sc, col;
            float px, py, pz, t, t2, t3, vz, exx, exy, size, q;
            float u0, v0, u1, v1;
            uint32_t a, z, rgba, x[4], y[4];
            acid_word *w = (acid_word *)p;
            int32_t sx, sy;

            // eGetClipFlags, eMulVector4, eRotTransPers, hermite_parameter
            // and eSin are here in line, each only as far as the particle
            // gets and only the lanes it uses. tools/particle_cuts_check.py
            // holds the packets to the calls'.
            pnext = pn->next;
            __builtin_prefetch(pnext);
            px = pa->X;
            py = pa->Y;
            pz = pa->Z;
            acid_transform(&cl, wc, px, py, pz);
            if (acid_past(cl.x, cl.w) || acid_past(cl.y, cl.w)
                || acid_past(cl.z, cl.w))
                continue;
            t = 1.0f - (float)(int16_t)pa->Life * 0.0009765625f * inv_life;
            t2 = t * t;
            t3 = t2 * t;
            vz = px * wv->v0.z;
            exx = t3 * xb.v0.x;
            exy = t3 * xb.v0.y;
            vz += py * wv->v1.z;
            exx += t2 * xb.v1.x;
            exy += t2 * xb.v1.y;
            vz += pz * wv->v2.z;
            exx += t * xb.v2.x;
            exy += t * xb.v2.y;
            vz += wv->v3.z;
            exx += xb.v3.x;
            exy += xb.v3.y;
            size = 0.0f;
            if (0.0f < exx)
                size = exx * h / vz;
            if (max_size < size)
                size = max_size;
            if (!(1.0f < size) || !(vz < far_clip))
                continue;

            acid_transform(&sc, ws, px, py, pz);
            q = 1.0f / sc.w;
            a = (uint16_t)pa->Angle;
            if (a & 1)
                a = (a - ((uint32_t)ee_trunc_w(exy) & 0xffffu)) & 0xffffu;
            else
                a = (a + ((uint32_t)ee_trunc_w(exy) & 0xffffu)) & 0xffffu;
            sx = ee_trunc_w(sc.x * q);
            z = (uint32_t)((int32_t)(acid_bits(sc.z * q) & 0x0fffffffu)
                           >> zshift);
            sy = ee_trunc_w(sc.y * q);
            if (a == 0) {
                uint32_t hy = (uint32_t)ee_trunc_w(size * (0.875f * 8.0f));
                uint32_t hx = (uint32_t)ee_trunc_w(size * (1.0f * 8.0f));
                uint32_t x16 = (uint32_t)sx << 4, y16 = (uint32_t)sy << 4;

                x[0] = x16 - hx;
                y[0] = y16 - hy;
                x[1] = x16 + hx;
                y[1] = y16 - hy;
                x[2] = x16 - hx;
                y[2] = y16 + hy;
                x[3] = x16 + hx;
                y[3] = y16 + hy;
            } else {
                // The corners turned as VU0 does it: (u, v) of plus or
                // minus the size, by the turn's two rows, x by 8 and y by
                // 7 (the GS's pixels are 7/8 as tall), plus the centre,
                // truncated. Of the eight sums two are not another's
                // negative: c u + s u and c u - s u.
                float c, sn, cu, su, sum, dif, sum8, dif8, sum7, dif7;
                float fx = (float)(int32_t)((uint32_t)sx << 4);
                float fy = (float)(int32_t)((uint32_t)sy << 4);

                eSinCosBam(a, &sn, &c);     // gp-32080, gp-32076
                cu = c * size;
                su = sn * size;
                sum = cu + su;
                dif = cu - su;
                sum8 = sum * 8.0f;
                dif8 = dif * 8.0f;
                sum7 = sum * 7.0f;
                dif7 = dif * 7.0f;
                x[0] = (uint32_t)ee_trunc_w(fx - dif8);
                y[0] = (uint32_t)ee_trunc_w(fy - sum7);
                x[1] = (uint32_t)ee_trunc_w(fx + sum8);
                y[1] = (uint32_t)ee_trunc_w(fy - dif7);
                x[2] = (uint32_t)ee_trunc_w(fx - sum8);
                y[2] = (uint32_t)ee_trunc_w(fy + dif7);
                x[3] = (uint32_t)ee_trunc_w(fx + dif8);
                y[3] = (uint32_t)ee_trunc_w(fy + sum7);
            }
            depth_sum += (float)ee_trunc_w(vz);
            count++;

            col.x = t3 * cb.v0.x;
            col.y = t3 * cb.v0.y;
            col.z = t3 * cb.v0.z;
            col.w = t3 * cb.v0.w;
            col.x += t2 * cb.v1.x;
            col.y += t2 * cb.v1.y;
            col.z += t2 * cb.v1.z;
            col.w += t2 * cb.v1.w;
            col.x += t * cb.v2.x;
            col.y += t * cb.v2.y;
            col.z += t * cb.v2.z;
            col.w += t * cb.v2.w;
            col.x += cb.v3.x;
            col.y += cb.v3.y;
            col.z += cb.v3.z;
            col.w += cb.v3.w;
            rgba = acid_byte(col.x) | acid_byte(col.y) << 8
                 | acid_byte(col.z) << 16 | acid_byte(col.w) << 24;
            u0 = (float)(int32_t)(pa->Frame & col_mask) * du;
            v0 = (float)(int32_t)(((uint32_t)pa->Frame >> (sw & 31))
                                  & row_mask) * dv;
            u1 = u0 + du;
            v1 = v0 + dv;

            w[0] = 0x54;                            // PRIM
            w[1] = 0;
            w[2] = rgba;                            // RGBAQ, Q = 1
            w[3] = 0x3f800000u;
            w[4] = w[12] = acid_bits(u0);           // ST, then XYZ2
            w[8] = w[16] = acid_bits(u1);
            w[5] = w[9] = acid_bits(v0);
            w[13] = w[17] = acid_bits(v1);
            w[6] = y[0] << 16 | (x[0] & 0xffffu);
            w[10] = y[1] << 16 | (x[1] & 0xffffu);
            w[14] = y[2] << 16 | (x[2] & 0xffffu);
            w[18] = y[3] << 16 | (x[3] & 0xffffu);
            w[7] = w[11] = w[15] = w[19] = z;
            p += 20 * sizeof *w;
        }

        if (count == 0 || acid_words_left(end, p) < 33)
            continue;
        {
            uint32_t tag[4];
            float avg;

            tag[0] = (uint32_t)count | 0x8000u;     // NLOOP, EOP
            tag[1] = 0xa42a4000u;                   // REGLIST, PRIM 0x54, 10
            tag[2] = 0x42424210u;                   // PRIM RGBAQ ST XYZ2 ...
            tag[3] = 0x42u;
            memcpy(pkt, tag, sizeof tag);
            avg = depth_sum / (float)count;
            if (CurrentBufferEnd < p) {
                FrameMallocFailed = 1;
                FrameMallocFailAmount += (uint32_t)(CurrentBufferEnd - p);
            }
            total += count;
            CurrentBufferPos = p;
            if (gEAttachDirectDataFn != NULL)
                gEAttachDirectDataFn(tex, avg, pkt,
                                     (uint16_t)(count * 5 + 1));
        }
    }
    s->RenderTime += bGetTickerDifference(start, bGetStatTicker());
    s->NumVisibleParticles += total;
}
