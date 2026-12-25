// The particles' packets and turns as they are now, held to what they were
// before TASKS 46's rewrite of 2026-12-24: eSinCosBam to eSin for every
// angle, and acid_system_render_effects' packets and
// acid_system_do_time_step's particles to the old functions', kept here. tools/particle_cuts_check.py builds and runs it.

#include <fenv.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

// The unit itself, for the old function to use its statics.
#include "acidsys.c"

// ------------------------------------------------------- as they were

// A lane of the colour, vmini'd to 255, vmax'd to 0 and vftoi0'd.
static uint32_t old_byte(float c)
{
    if (255.0f < c)
        c = 255.0f;
    if (c < 0.0f)
        c = 0.0f;
    return (uint32_t)ee_trunc_w(c);
}

// A turned corner (u, v) of the sprite, as VU0 does it: the turn's two
// rows times u and v through ACC (its z and w terms add zeros), x by 8 and
// y by 7 (the GS's pixels are 7/8 as tall), plus the centre, truncated.
static void old_corner(uint32_t *x, uint32_t *y, float c, float sn,
                        float u, float v, float fx, float fy)
{
    float px = c * u + -sn * v;
    float py = sn * u + c * v;

    *x = (uint32_t)ee_trunc_w(px * 8.0f + fx);
    *y = (uint32_t)ee_trunc_w(py * 7.0f + fy);
}

static void old_render(AcidEffectSystem *s, struct eView *view)
{
    uint32_t start = bGetTicker();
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
            bVector4 pos, vv, sc, ex, col;
            float t, size, u0, v0, u1, v1;
            uint32_t a, z, rgba, x[4], y[4], w[20];
            int32_t sx, sy;
            int i;

            pnext = pn->next;
            pos.x = pa->X;
            pos.y = pa->Y;
            pos.z = pa->Z;
            pos.w = 1.0f;
            t = 1.0f - (float)(int16_t)pa->Life * 0.0009765625f * inv_life;
            if (eGetClipFlags(&pos, wc) != 0)
                continue;
            eMulVector4(&vv, wv, &pos);
            eRotTransPers(&sc, ws, &pos);
            hermite_parameter(&ex, &xb, t);
            size = 0.0f;
            if (0.0f < ex.x)
                size = ex.x * h / vv.z;
            if (max_size < size)
                size = max_size;
            if (!(1.0f < size) || !(vv.z < far_clip))
                continue;

            a = (uint16_t)pa->Angle;
            if (a & 1)
                a = (a - ((uint32_t)ee_trunc_w(ex.y) & 0xffffu)) & 0xffffu;
            else
                a = (a + ((uint32_t)ee_trunc_w(ex.y) & 0xffffu)) & 0xffffu;
            sx = ee_trunc_w(sc.x);
            z = (uint32_t)((int32_t)(acid_bits(sc.z) & 0x0fffffffu)
                           >> (acidz & 31));
            sy = ee_trunc_w(sc.y);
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
                float ang = (float)(int32_t)a
                          * 9.58738019107841e-05f;      // gp-32080, 2 pi/65536
                float c = eSin(ang + 1.57079649f);      // gp-32076, 0x3fc90fdc
                float sn = eSin(ang);
                float fx = (float)(int32_t)((uint32_t)sx << 4);
                float fy = (float)(int32_t)((uint32_t)sy << 4);

                old_corner(&x[0], &y[0], c, sn, -size, -size, fx, fy);
                old_corner(&x[1], &y[1], c, sn, size, -size, fx, fy);
                old_corner(&x[2], &y[2], c, sn, -size, size, fx, fy);
                old_corner(&x[3], &y[3], c, sn, size, size, fx, fy);
            }
            depth_sum += (float)ee_trunc_w(vv.z);
            count++;

            hermite_parameter(&col, &cb, t);
            rgba = old_byte(col.x) | old_byte(col.y) << 8
                 | old_byte(col.z) << 16 | old_byte(col.w) << 24;
            u0 = (float)(int32_t)(pa->Frame & col_mask) * du;
            v0 = (float)(int32_t)(((uint32_t)pa->Frame >> (sw & 31))
                                  & row_mask) * dv;
            u1 = u0 + du;
            v1 = v0 + dv;

            w[0] = 0x54;                            // PRIM
            w[1] = 0;
            w[2] = rgba;                            // RGBAQ, Q = 1
            w[3] = 0x3f800000u;
            for (i = 0; i < 4; i++) {
                w[4 + i * 4] = acid_bits(i & 1 ? u1 : u0);      // ST
                w[5 + i * 4] = acid_bits(i & 2 ? v1 : v0);
                w[6 + i * 4] = y[i] << 16 | (x[i] & 0xffffu);   // XYZ2
                w[7 + i * 4] = z;
            }
            memcpy(p, w, sizeof w);
            p += sizeof w;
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
    s->RenderTime += bGetTickerDifference(start, bGetTicker());
    s->NumVisibleParticles += total;
}

static void old_step(AcidEffectSystem *s, float dt)
{
    uint32_t start = bGetTicker();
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
        float grav = -d->Gravity, drag = d->Drag;
        bNode *pn, *pnext;

        next = n->next;
        if ((int8_t)d->AnimFPS != 0)
            fpsd = ee_trunc_w(1.0f / (float)(int8_t)d->AnimFPS * 1024.0f);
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
            uint32_t frame;
            float spd, vx, vy, vz, inh, x, y, z, sx, sy, sz, len, inv;

            pnext = pn->next;
            if (nl <= 0) {
                unlink_node(pn);
                acid_particle_delete(p, 3);
                continue;
            }
            frame = p->Frame;
            if (fpsd != 0)
                frame = (uint32_t)(int32_t)((int32_t)frame + old / fpsd
                                            - nl / fpsd) & (uint32_t)mask;
            spd = (float)p->Speed * 0.0078125f * (1.0f / 127.0f); // gp-32088
            vx = (float)p->VX * spd;
            vy = (float)p->VY * spd;
            vz = (float)p->VZ * spd;
            inh = (float)p->Inherit * (1.0f / 255.0f);             // gp-32084
            x = p->X;
            y = p->Y;
            z = p->Z;
            sx = vx < 0.0f ? 1.0f : -1.0f;
            sy = vy < 0.0f ? 1.0f : -1.0f;
            sz = vz < 0.0f ? 1.0f : -1.0f;
            vz = vz + (grav + sz * vz * (vz * drag)) * dt;
            vx = vx + sx * drag * (vx * vx) * dt;
            vy = vy + sy * drag * (vy * vy) * dt;
            z += vz * dt;
            x += vx * dt;
            y += vy * dt;
            if (d->MotionLive) {
                z += cvz * inh;
                x += cvx * inh;
                y += cvy * inh;
            }
            len = sqrtf(vx * vx + vy * vy + vz * vz);
            inv = 1.0f / len;
            p->Frame = (uint8_t)frame;
            p->Life = (uint16_t)nl;
            p->Speed = (uint16_t)ee_trunc_w(len * 128.0f);
            p->X = x;
            p->Y = y;
            p->Z = z;
            p->VZ = (int8_t)ee_trunc_w(vz * inv * 127.0f);
            p->VY = (int8_t)ee_trunc_w(vy * inv * 127.0f);
            p->VX = (int8_t)ee_trunc_w(vx * inv * 127.0f);
        }
        if (g->ParticleList.next == &g->ParticleList) {
            unlink_node(&g->Node);
            acid_active_group_delete(g, 3);
        }
    }
    s->UpdateTime = bGetTickerDifference(start, bGetTicker());
}

// ------------------------------------------------------- the stand-ins

#define FRAME_SIZE (1000 * 80 + 64)
#define PARTICLES  600

uint8_t* CurrentBufferPos;
uint8_t* CurrentBufferEnd;
int32_t  FrameMallocFailed;
uint32_t FrameMallocFailAmount;

static uint8_t  s_frame[2][FRAME_SIZE] __attribute__((aligned(16)));
static float    s_avg[2][8];
static int      s_calls[2];
static int      s_side;
static uint64_t s_seed = 88172645463325252ull;

static void attached(void* tex, float z, void* data, uint16_t qwc)
{
    (void)tex;
    (void)data;
    if (s_calls[s_side] < 7) {
        s_avg[s_side][s_calls[s_side]] = z;
    }
    s_calls[s_side] += 1 + (qwc << 8);
}

static uint32_t rnd(void)
{
    s_seed ^= s_seed << 13;
    s_seed ^= s_seed >> 7;
    s_seed ^= s_seed << 17;
    return (uint32_t)(s_seed >> 16);
}

static float between(float lo, float hi)
{
    return lo + (hi - lo) * (float)(rnd() & 0xffffff) / 16777216.0f;
}

static void random_matrix(bMatrix4* m, float size)
{
    float* f = &m->v0.x;
    int    i;

    for (i = 0; i < 16; i++) {
        f[i] = between(-size, size);
    }
}

#define STEP_PARTICLES 200

extern long particle_cuts_frees;            // particle_cuts_stubs.c

// One group stepped by the old function and by the new, from the same
// particles: what is left of each, and where, must be the same bytes.
static long step_check(long* stepped, long* died, long* animated)
{
    static AcidParticle     parts[2][STEP_PARTICLES], start[STEP_PARTICLES];
    static AcidEmitterData  data;
    static AcidActiveGroup  group[2];
    static AcidEffectSystem sys[2];
    static Car              car;
    static const float kDt[8] = { 1.0f / 60.0f, 1.0f / 60.0f, 1.0f / 30.0f,
                                  1.0f / 32.0f, 0.0f, 0.25f, 0.001f,
                                  -1.0f / 60.0f };
    long differ = 0;
    long freed[2];
    int  it, i, side, round;

    for (it = 0; it < 12000; it++) {
        float dt = kDt[rnd() % 8];
        int   n  = 1 + (int)(rnd() % STEP_PARTICLES);

        fesetround(it & 1 ? FE_TONEAREST : FE_TOWARDZERO);
        memset(&data, 0, sizeof data);
        data.ContactSheetW = (uint8_t)(rnd() % 5);
        data.ContactSheetH = (uint8_t)(rnd() % 5);
        data.AnimFPS       = (uint8_t)(rnd() % 4 ? rnd() : 0);
        data.MotionLive    = (uint8_t)(rnd() % 2);
        data.MotionInherit = rnd() % 4 ? between(0.0f, 1.0f) : 0.0f;
        data.Gravity       = rnd() % 4 ? between(-20.0f, 20.0f) : 0.0f;
        data.Drag          = rnd() % 4 ? between(-0.1f, 2.0f) : 0.0f;
        car.State.Velocity.x = between(-90.0f, 90.0f);
        car.State.Velocity.y = between(-90.0f, 90.0f);
        car.State.Velocity.z = between(-90.0f, 90.0f);
        for (i = 0; i < n; i++) {
            AcidParticle* p = &start[i];

            p->Life    = (uint16_t)(rnd() % 8 ? rnd() % 4096 : rnd());
            p->Angle   = (int16_t)rnd();
            p->Speed   = (uint16_t)(rnd() % 8 ? rnd() % 8192
                                    : rnd() % 2 ? rnd() : 0);
            p->Inherit = (uint8_t)rnd();
            p->Pad     = (uint8_t)rnd();
            p->X       = rnd() % 16 ? between(-5000.0f, 5000.0f) : -0.0f;
            p->Y       = rnd() % 16 ? between(-5000.0f, 5000.0f) : -0.0f;
            p->Z       = rnd() % 16 ? between(-100.0f, 500.0f) : -0.0f;
            p->VX      = (int8_t)(rnd() % 8 ? rnd() : 0);
            p->VY      = (int8_t)(rnd() % 8 ? rnd() : 0);
            p->VZ      = (int8_t)(rnd() % 8 ? rnd() : 0);
            p->Frame   = (uint8_t)rnd();
        }
        for (side = 0; side < 2; side++) {
            AcidEffectSystem* s = &sys[side];
            AcidActiveGroup*  g = &group[side];

            memcpy(parts[side], start, sizeof start);
            memset(s, 0, sizeof *s);
            memset(g, 0, sizeof *g);
            s->ActiveGroupList.next = s->ActiveGroupList.prev
                = &s->ActiveGroupList;
            s->AutoEmitterList.next = s->AutoEmitterList.prev
                = &s->AutoEmitterList;
            g->ParticleList.next = g->ParticleList.prev = &g->ParticleList;
            g->EmitterData = &data;
            g->pCar        = it % 3 ? &car : NULL;
            for (i = 0; i < n; i++) {
                add_tail(&g->ParticleList, &parts[side][i].Node);
            }
            add_tail(&s->ActiveGroupList, &g->Node);
            particle_cuts_frees = 0;
            for (round = 0; round < 3; round++) {
                if (side == 0) {
                    old_step(s, dt);
                } else {
                    acid_system_do_time_step(s, dt);
                }
            }
            freed[side] = particle_cuts_frees;
        }
        *stepped += n;
        *animated += data.AnimFPS != 0;
        {
            bNode* a = group[0].ParticleList.next;
            bNode* b = group[1].ParticleList.next;
            long   left = 0;
            int    same = (sys[0].ActiveGroupList.next
                           == &sys[0].ActiveGroupList)
                       == (sys[1].ActiveGroupList.next
                           == &sys[1].ActiveGroupList);

            while (same && a != &group[0].ParticleList
                   && b != &group[1].ParticleList) {
                same = (AcidParticle*)a - parts[0]
                    == (AcidParticle*)b - parts[1];
                left++;
                a = a->next;
                b = b->next;
            }
            same = same && freed[0] == freed[1] && a == &group[0].ParticleList
                && b == &group[1].ParticleList;
            for (i = 0; i < n; i++) {
                same = same && memcmp(&parts[0][i].Life, &parts[1][i].Life,
                                      sizeof(AcidParticle)
                                      - offsetof(AcidParticle, Life)) == 0;
            }
            *died += n - left;
            differ += !same;
        }
    }
    fesetround(FE_TONEAREST);
    return differ;
}

// acid_quotient against the divide, for every pair a step can ask for.
static long quotient_check(void)
{
    long     differ = 0;
    uint32_t n, q;

    for (q = 2; q <= 1024; q++) {
        uint32_t recip = acid_reciprocal(q);

        for (n = 0; n < 65536; n++) {
            differ += (uint32_t)acid_quotient((int32_t)n, recip) != n / q;
        }
    }
    return differ;
}

int main(void)
{
    long stepped = 0, died = 0, animated = 0, step_differ;
    static const int kMode[2] = { FE_TONEAREST, FE_TOWARDZERO };
    static AcidParticle    parts[PARTICLES];
    static AcidEmitterData data;
    static AcidActiveGroup group;
    static AcidEffectSystem sys;
    static eView           view;
    static Camera          cam;
    static bMatrix4        wv, wc, ws;
    long turns = 0, sprites = 0, seen = 0, turned = 0, differ = 0;
    int  m, it, i, side;

    for (m = 0; m < 2; m++) {
        fesetround(kMode[m]);
        for (i = 0; i < 65536; i++) {
            float theta = (float)i * 9.58738019107841e-05f;
            float want[2], got[2];

            want[0] = eSin(theta);
            want[1] = eSin(theta + 1.57079649f);
            eSinCosBam((uint32_t)i, &got[0], &got[1]);
            turns++;
            differ += memcmp(want, got, sizeof want) != 0;
        }
    }
    fesetround(FE_TONEAREST);

    gEAttachDirectDataFn  = attached;
    view.pCamera          = &cam;
    view.WorldViewMatrix  = &wv;
    view.WorldClipMatrix  = &wc;
    view.WorldScreenMatrix = &ws;
    for (it = 0; it < 3000; it++) {
        long  used[2];
        float far = between(20.0f, 400.0f);
        int   n   = 1 + (int)(rnd() % PARTICLES);

        // A view looking down z from the origin, its place on the screen
        // about the GS's middle, and every so often no view at all.
        random_matrix(&wv, 0.02f);
        wv.v0.x += 1.0f;
        wv.v1.y += 1.0f;
        wv.v2.z += 1.0f;
        wv.v0.w = wv.v1.w = wv.v2.w = 0.0f;
        wv.v3.w = 1.0f;
        wc = wv;
        for (i = 0; i < 4; i++) {
            bVector4* r = &wc.v0 + i;
            bVector4* s = &ws.v0 + i;

            r->w = r->z;
            r->z = r->z * 1.01f - (i == 3 ? 1.0f : 0.0f);
            s->x = r->x * 320.0f + r->w * 2048.0f;
            s->y = r->y * 240.0f + r->w * 2048.0f;
            s->z = r->z * between(1000.0f, 1.6e7f);
            s->w = r->w;
        }
        if (it % 8 == 7) {
            random_matrix(&wc, 2.0f);
            random_matrix(&ws, 1000.0f);
        }

        memset(&data, 0, sizeof data);
        data.Life          = between(0.2f, 4.0f);
        data.Texture       = (void*)&data;
        data.MaxPixelSize  = rnd() % 3 ? between(2.0f, 300.0f) : 0.0f;
        data.FarClip       = far;
        data.ContactSheetW = (int8_t)(rnd() % 4);
        data.ContactSheetH = (int8_t)(rnd() % 4);
        random_matrix(&data.ColourBasis, 200.0f);
        random_matrix(&data.ExtraBasis, 1.0f);
        data.ColourBasis.v3.x = between(-100.0f, 400.0f);
        data.ExtraBasis.v3.x = between(0.0f, 4.0f);
        data.ExtraBasis.v3.y = rnd() % 4 ? between(-70000.0f, 70000.0f) : 0.0f;
        if (rnd() % 4 == 0) {           // no turn, so the plain corners
            data.ExtraBasis.v0.y = data.ExtraBasis.v1.y = 0.0f;
            data.ExtraBasis.v2.y = data.ExtraBasis.v3.y = 0.0f;
        }
        memset(&group, 0, sizeof group);
        group.EmitterData = &data;
        group.ParticleList.next = group.ParticleList.prev = &group.ParticleList;
        for (i = 0; i < n; i++) {
            AcidParticle* p = &parts[i];

            p->Z     = between(-5.0f, far * 1.2f);
            p->X     = p->Z * between(-1.2f, 1.2f);
            p->Y     = p->Z * between(-1.2f, 1.2f);
            p->Life  = (uint16_t)(rnd() % 8 ? rnd() % 4096 : rnd());
            p->Angle = (uint16_t)(rnd() % 3 ? rnd() : 0);
            p->Frame = (uint8_t)rnd();
            add_tail(&group.ParticleList, (bNode*)p);
        }
        memset(&sys, 0, sizeof sys);
        sys.ActiveGroupList.next = sys.ActiveGroupList.prev
            = &sys.ActiveGroupList;
        add_tail(&sys.ActiveGroupList, &group.Node);
        view.ID = 1;
        cam.CurrentKey.FieldOfView = (uint16_t)(6000 + rnd() % 12000);
        acidz = (int32_t)(rnd() % 9);

        for (side = 0; side < 2; side++) {
            s_side           = side;
            s_calls[side]    = 0;
            s_avg[side][0]   = 0.0f;
            // Now and then the frame's memory runs out part way.
            CurrentBufferPos = s_frame[side];
            CurrentBufferEnd = s_frame[side]
                + (it % 16 == 5 ? 80 * 40 : FRAME_SIZE);
            if (side == 0) {
                old_render(&sys, &view);
            } else {
                acid_system_render_effects(&sys, &view);
            }
            used[side] = (long)(CurrentBufferPos - s_frame[side]);
        }
        sprites += n;
        if (used[0] > 0) {
            seen += (used[0] - 16) / 80;
        }
        turned += used[0] > 16 && data.ExtraBasis.v3.y != 0.0f;
        if (used[0] != used[1] || s_calls[0] != s_calls[1]
            || memcmp(s_avg[0], s_avg[1], sizeof(float)) != 0
            || memcmp(s_frame[0], s_frame[1], (size_t)used[0]) != 0) {
            differ++;
        }
    }
    printf("%ld turns, %ld particles, %ld drawn, %ld groups turned: "
           "%ld differ\n", turns, sprites, seen, turned, differ);
    differ += quotient_check();
    step_differ = step_check(&stepped, &died, &animated);
    printf("%ld particles stepped 3 times, %ld died, %ld groups animated, "
           "1023 divisors: %ld differ\n", stepped, died, animated,
           differ + step_differ);
    return differ + step_differ != 0;
}
