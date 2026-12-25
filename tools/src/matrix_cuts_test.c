// bMulMatrix, geosolid_model, geocull_planes and geocull_box_in as they are now, held
// to what they were before TASKS 46's rewrite of 2026-12-24: the same
// numbers to the bit (any NaN for a NaN) and the same verdicts.
// tools/matrix_cuts_check.py builds and runs it.

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "bmatrix.h"
#include "geocull.h"
#include "geosolidunif.h"

#define GEOCULL_MARGIN 2e-4f

// ------------------------------------------------------- as they were

static void old_model(const float projection[4][4], const float modelView[4][4],
                    const float fogRow[4], const float lightVec[3],
                    GeoSolidModel* out)
{
    int i, j;

    // Row i of P M', where M' is the model-view with its last row (0, 0,
    // 0, 1): the view-space position the old shader made had a w of 1.
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            float s = projection[i][0] * modelView[0][j]
                      + projection[i][1] * modelView[1][j]
                      + projection[i][2] * modelView[2][j];

            out->mvp[i][j] = j == 3 ? s + projection[i][3] : s;
        }
    }
    // The fog's row the same way: a row vector times M'.
    for (j = 0; j < 4; j++) {
        float s = fogRow[0] * modelView[0][j] + fogRow[1] * modelView[1][j]
                  + fogRow[2] * modelView[2][j];

        out->fog[j] = j == 3 ? s + fogRow[3] : s;
    }
    // L . (M n) = (L M) . n over the upper 3x3, with the normal's 1/127.
    for (j = 0; j < 3; j++) {
        out->light[j] = (lightVec[0] * modelView[0][j]
                         + lightVec[1] * modelView[1][j]
                         + lightVec[2] * modelView[2][j]) * (1.0f / 127.0f);
    }
    out->light[3] = 0.0f;
}

static void old_planes(const float mvp[4][4], GeoCullPlanes* out)
{
    static const int   row[4]  = { 0, 0, 1, 1 };
    static const float sign[4] = { 1.0f, -1.0f, 1.0f, -1.0f };
    int                i, j;

    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            out->pl[i][j]  = mvp[3][j] + sign[i] * mvp[row[i]][j];
            out->mag[i][j] = fabsf(mvp[3][j]) + fabsf(mvp[row[i]][j]);
        }
        // The corner furthest along the plane's normal, and the nearest.
        for (j = 0; j < 3; j++) {
            bool up = out->pl[i][j] >= 0.0f;

            out->farAt[i][j]  = (uint8_t)(up ? 3 + j : j);
            out->nearAt[i][j] = (uint8_t)(up ? j : 3 + j);
        }
    }
}

static int old_box_in(const GeoCullPlanes* planes, const GeoCluster* box,
                   unsigned mask, unsigned* across)
{
    const float* c    = (const float*)box;
    unsigned     part = 0;
    float        a[3];
    int          i, k;

    // The largest size of each coordinate in the box, for the margin.
    for (k = 0; k < 3; k++) {
        float lo = fabsf(box->lo[k]);
        float hi = fabsf(box->hi[k]);

        a[k] = lo > hi ? lo : hi;
    }
    for (i = 0; i < 4; i++) {
        const float*   p    = planes->pl[i];
        const float*   m    = planes->mag[i];
        const uint8_t* f    = planes->farAt[i];
        const uint8_t* n    = planes->nearAt[i];
        float          far  = p[3];
        float          near = p[3];
        float          margin;

        if (!(mask >> i & 1u)) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            far  += p[k] * c[f[k]];
            near += p[k] * c[n[k]];
        }
        margin = GEOCULL_MARGIN * (m[0] * a[0] + m[1] * a[1] + m[2] * a[2]
                                   + m[3]);
        if (far < -margin) {
            return GEOCULL_OUT;
        }
        if (!(near >= 0.0f)) {
            part |= 1u << i;
        }
    }
    if (across != NULL) {
        *across = part;
    }
    return part ? GEOCULL_PART : GEOCULL_IN;
}

static void old_row(bVector4 *out, const bVector4 *r,
                             const bMatrix4 *m)
{
    out->x = r->x * m->v0.x + r->y * m->v1.x + r->z * m->v2.x
             + r->w * m->v3.x;
    out->y = r->x * m->v0.y + r->y * m->v1.y + r->z * m->v2.y
             + r->w * m->v3.y;
    out->z = r->x * m->v0.z + r->y * m->v1.z + r->z * m->v2.z
             + r->w * m->v3.z;
    out->w = r->x * m->v0.w + r->y * m->v1.w + r->z * m->v2.w
             + r->w * m->v3.w;
}

// 0x002426f8. *o = *m2 * *m1 -- each row of m2 transformed by m1.
static void old_mul(bMatrix4 *o, const bMatrix4 *m1, const bMatrix4 *m2)
{
    bMatrix4 t;

    old_row(&t.v0, &m2->v0, m1);
    old_row(&t.v1, &m2->v1, m1);
    old_row(&t.v2, &m2->v2, m1);
    old_row(&t.v3, &m2->v3, m1);
    *o = t;
}

// ------------------------------------------------------------ the check

static uint64_t s_seed = 88172645463325252ull;

static uint32_t rnd(void)
{
    s_seed ^= s_seed << 13;
    s_seed ^= s_seed >> 7;
    s_seed ^= s_seed << 17;
    return (uint32_t)(s_seed >> 16);
}

// A number of a matrix's or a box's size, or with `wild` now and then an
// infinity, a NaN, a zero of either sign, a denormal or the largest.
static float number(int wild)
{
    static const uint32_t odd[8] = {
        0x7f800000u, 0xff800000u, 0x80000000u, 0u, 0x7fc00000u,
        0xffc00000u, 1u, 0x7f7fffffu,
    };

    if (wild && rnd() % 12 == 0) {
        float f;

        memcpy(&f, &odd[rnd() % 8], sizeof f);
        return f;
    }
    return (float)((int)(rnd() % 200001) - 100000)
           / (rnd() % 3 ? 977.0f : 50000.0f);
}

static int same(const void* a, const void* b, int n)
{
    const float* x = (const float*)a;
    const float* y = (const float*)b;
    int          i;

    for (i = 0; i < n; i++) {
        if (!(x[i] != x[i] && y[i] != y[i])
            && memcmp(&x[i], &y[i], sizeof x[i]) != 0) {
            return 0;
        }
    }
    return 1;
}

int main(void)
{
    long products = 0, models = 0, planes = 0, boxes = 0, differ = 0;
    long verdict[3] = { 0, 0, 0 };
    int  it, i, j, k;

    for (it = 0; it < 400000; it++) {
        int           wild = it % 4 == 0;
        int           nan  = 0;
        float         p[4][4], m[4][4], pr[4][4], mr[4][4], fog[4], l[3];
        GeoSolidModel was, is, rev;
        GeoCullPlanes a, b;

        for (i = 0; i < 4; i++) {
            for (j = 0; j < 4; j++) {
                p[i][j]      = number(wild);
                m[i][j]      = number(wild);
                pr[i][3 - j] = p[i][j];
                mr[i][3 - j] = m[i][j];
            }
            fog[i] = number(wild);
        }
        for (i = 0; i < 3; i++) {
            l[i] = number(wild);
        }
        // The product apart, and in place of either side, as callers do.
        {
            bMatrix4 l1, l2, was4, is4, in1, in2;
            bVector4 v, wasv, isv;

            memcpy(&l1, p, sizeof l1);
            memcpy(&l2, m, sizeof l2);
            memcpy(&v, fog, sizeof v);
            in1 = l1;
            in2 = l2;
            old_mul(&was4, &l1, &l2);
            bMulMatrix(&is4, &l1, &l2);
            bMulMatrix(&in1, &in1, &l2);
            bMulMatrix(&in2, &l1, &in2);
            old_row(&wasv, &v, &l1);
            bMulMatrixVec4(&isv, &l1, &v);
            products++;
            if (!same(&was4, &is4, 16) || !same(&was4, &in1, 16)
                || !same(&was4, &in2, 16) || !same(&wasv, &isv, 4)) {
                differ++;
            }
        }
        old_model((const float(*)[4])p, (const float(*)[4])m, fog, l, &was);
        geosolid_model((const float(*)[4])p, (const float(*)[4])m, fog, l,
                       &is);
        geosolid_model_wzyx((const float(*)[4])pr, (const float(*)[4])mr, fog,
                            l, &rev);
        models++;
        if (!same(&was, &is, 24) || !same(&was, &rev, 24)) {
            differ++;
        }

        old_planes((const float(*)[4])was.mvp, &a);
        geocull_planes((const float(*)[4])was.mvp, &b);
        planes++;
        for (i = 0; i < 16; i++) {
            nan |= a.pl[i / 4][i % 4] != a.pl[i / 4][i % 4];
        }
        // A NaN's sign picks its corners, and any corner by it is a NaN.
        if (!same(a.pl, b.pl, 16) || !same(a.mag, b.mag, 16)
            || (!nan && (memcmp(a.farAt, b.farAt, sizeof a.farAt) != 0
                         || memcmp(a.nearAt, b.nearAt,
                                   sizeof a.nearAt) != 0))) {
            differ++;
        }

        for (k = 0; k < 6; k++) {
            float      size = k < 3 ? 0.05f : 1.0f;
            unsigned   mask = k % 2 ? GEOCULL_ALL : rnd() & GEOCULL_ALL;
            unsigned   was_across = 99, across = 99;
            GeoCluster c;
            int        r0, r1;

            for (i = 0; i < 3; i++) {
                float x = number(wild) * size;
                float y = number(wild) * size;

                c.lo[i] = x < y ? x : y;
                c.hi[i] = x < y ? y : x;
            }
            r0 = old_box_in(&a, &c, mask, &was_across);
            r1 = geocull_box_in(&b, &c, mask, &across);
            boxes++;
            verdict[r0]++;
            if (r0 != r1 || was_across != across
                || geocull_out(&b, &c, mask) != (r0 == GEOCULL_OUT)) {
                differ++;
            }
        }
    }
    printf("%ld products, %ld models, %ld planes, %ld boxes (%ld out, %ld across, %ld in): "
           "%ld differ\n", products, models, planes, boxes, verdict[0], verdict[1],
           verdict[2], differ);
    return differ != 0;
}
