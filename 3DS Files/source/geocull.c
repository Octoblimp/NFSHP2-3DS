// The clusters' boxes and their test against the view (geocull.h).

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "geocull.h"

// The margin's share of the terms: a dp4 on the PICA rounds the vertex,
// the matrix and each product and sum to 16 bits of mantissa, some seven
// roundings of 2^-17 at most, 5.3e-5 of the terms; twice that and more.
#define GEOCULL_MARGIN 2e-4f

static inline uint32_t bits(float f)
{
    uint32_t u;

    memcpy(&u, &f, sizeof u);
    return u;
}

// f >= 0 from its bits, -0 with it and a NaN not: the core's compare, where
// the VFP's stalls it for the flags.
static inline bool not_below(uint32_t u)
{
    return u <= 0x7f800000u || u == 0x80000000u;
}

void geocull_planes(const float mvp[4][4], GeoCullPlanes* out)
{
    const float wv[4] = { mvp[3][0], mvp[3][1], mvp[3][2], mvp[3][3] };
    int         i, j;

    // The planes go in pairs: w's row and x's, then w's and y's, added and
    // then subtracted, the two with the same terms.
    for (i = 0; i < 4; i += 2) {
        for (j = 0; j < 4; j++) {
            float w  = wv[j];
            float r  = mvp[i >> 1][j];
            float lo = w + r;
            float hi = w - r;
            float m  = fabsf(w) + fabsf(r);

            out->pl[i][j]      = lo;
            out->pl[i + 1][j]  = hi;
            out->mag[i][j]     = m;
            out->mag[i + 1][j] = m;
        }
    }
    // The corner furthest along each plane's normal, and the nearest.
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 3; j++) {
            int up = not_below(bits(out->pl[i][j])) ? 3 : 0;

            out->farAt[i][j]  = (uint8_t)(up + j);
            out->nearAt[i][j] = (uint8_t)(3 - up + j);
        }
    }
}

// A box's six floats, lo then hi, which farAt and nearAt index.
_Static_assert(offsetof(GeoCluster, hi) == 3 * sizeof(float)
               && sizeof(GeoCluster) == 6 * sizeof(float), "GeoCluster");

// The box's corner that `at` names against plane i.
static inline float corner(const GeoCullPlanes* planes, int i,
                           const uint8_t* at, const float* c)
{
    const float* p = planes->pl[i];
    float        s = p[3];

    s += p[0] * c[at[0]];
    s += p[1] * c[at[1]];
    s += p[2] * c[at[2]];
    return s;
}

// Whether a box whose far corner is at `far`, under 0, is beyond plane i by
// more than the margin. The margin is never under 0, so a far corner that
// is not under 0 needs none, and most are not.
static bool beyond(const GeoCullPlanes* planes, int i, const float* c,
                   float far)
{
    const float* m = planes->mag[i];
    float        a[3];
    float        margin;
    int          k;

    // The largest size of each coordinate in the box.
    for (k = 0; k < 3; k++) {
        float lo = fabsf(c[k]);
        float hi = fabsf(c[3 + k]);

        a[k] = lo > hi ? lo : hi;
    }
    margin = GEOCULL_MARGIN * (m[0] * a[0] + m[1] * a[1] + m[2] * a[2]
                               + m[3]);
    return far < -margin;
}

bool geocull_out(const GeoCullPlanes* planes, const GeoCluster* box,
                 unsigned mask)
{
    const float* c = (const float*)box;
    int          i;

    for (i = 0; mask != 0; i++, mask >>= 1) {
        if (mask & 1u) {
            float far = corner(planes, i, planes->farAt[i], c);

            if ((bits(far) >> 31) && beyond(planes, i, c, far)) {
                return true;
            }
        }
    }
    return false;
}

int geocull_box_in(const GeoCullPlanes* planes, const GeoCluster* box,
                   unsigned mask, unsigned* across)
{
    const float* c    = (const float*)box;
    unsigned     part = 0;
    int          i;

    if (mask == GEOCULL_ALL) {
        // The four planes' sums side by side, as geosolidunif.c's are.
        const float(*p)[4]   = planes->pl;
        const uint8_t(*f)[3] = planes->farAt;
        const uint8_t(*n)[3] = planes->nearAt;
        float s0 = p[0][3], s1 = p[1][3], s2 = p[2][3], s3 = p[3][3];

        s0 += p[0][0] * c[f[0][0]];
        s1 += p[1][0] * c[f[1][0]];
        s2 += p[2][0] * c[f[2][0]];
        s3 += p[3][0] * c[f[3][0]];
        s0 += p[0][1] * c[f[0][1]];
        s1 += p[1][1] * c[f[1][1]];
        s2 += p[2][1] * c[f[2][1]];
        s3 += p[3][1] * c[f[3][1]];
        s0 += p[0][2] * c[f[0][2]];
        s1 += p[1][2] * c[f[1][2]];
        s2 += p[2][2] * c[f[2][2]];
        s3 += p[3][2] * c[f[3][2]];
        if (((bits(s0) | bits(s1) | bits(s2) | bits(s3)) >> 31)
            && ((s0 < 0.0f && beyond(planes, 0, c, s0))
                || (s1 < 0.0f && beyond(planes, 1, c, s1))
                || (s2 < 0.0f && beyond(planes, 2, c, s2))
                || (s3 < 0.0f && beyond(planes, 3, c, s3)))) {
            return GEOCULL_OUT;
        }
        s0 = p[0][3];
        s1 = p[1][3];
        s2 = p[2][3];
        s3 = p[3][3];
        s0 += p[0][0] * c[n[0][0]];
        s1 += p[1][0] * c[n[1][0]];
        s2 += p[2][0] * c[n[2][0]];
        s3 += p[3][0] * c[n[3][0]];
        s0 += p[0][1] * c[n[0][1]];
        s1 += p[1][1] * c[n[1][1]];
        s2 += p[2][1] * c[n[2][1]];
        s3 += p[3][1] * c[n[3][1]];
        s0 += p[0][2] * c[n[0][2]];
        s1 += p[1][2] * c[n[1][2]];
        s2 += p[2][2] * c[n[2][2]];
        s3 += p[3][2] * c[n[3][2]];
        part = (not_below(bits(s0)) ? 0u : 1u)
             | (not_below(bits(s1)) ? 0u : 2u)
             | (not_below(bits(s2)) ? 0u : 4u)
             | (not_below(bits(s3)) ? 0u : 8u);
    } else {
        if (geocull_out(planes, box, mask)) {
            return GEOCULL_OUT;
        }
        for (i = 0; i < 4; i++) {
            if ((mask >> i & 1u)
                && !not_below(bits(corner(planes, i, planes->nearAt[i], c)))) {
                part |= 1u << i;
            }
        }
    }
    if (across != NULL) {
        *across = part;
    }
    return part ? GEOCULL_PART : GEOCULL_IN;
}

int geocull_box(const GeoCullPlanes* planes, const GeoCluster* box)
{
    return geocull_box_in(planes, box, GEOCULL_ALL, NULL);
}

int geocull_count(int count)
{
    return count > 0
         ? 1 + (count + GEO_CLUSTER_INDICES - 1) / GEO_CLUSTER_INDICES : 0;
}

static void box_empty(GeoCluster* b)
{
    int k;

    for (k = 0; k < 3; k++) {
        b->lo[k] = INFINITY;
        b->hi[k] = -INFINITY;
    }
}

// Grows a box to hold a point.
static void box_add(GeoCluster* b, const float* p)
{
    int k;

    for (k = 0; k < 3; k++) {
        if (p[k] < b->lo[k]) {
            b->lo[k] = p[k];
        }
        if (p[k] > b->hi[k]) {
            b->hi[k] = p[k];
        }
    }
}

int geocull_build(const float* pos, int stride, const uint16_t* idx,
                  int count, GeoCluster* out)
{
    int n = geocull_count(count);
    int c, i;

    if (n == 0) {
        return 0;
    }
    box_empty(&out[0]);
    for (c = 1; c < n; c++) {
        int first = (c - 1) * GEO_CLUSTER_INDICES;
        int end   = first + GEO_CLUSTER_INDICES < count
                  ? first + GEO_CLUSTER_INDICES : count;

        box_empty(&out[c]);
        for (i = first; i < end; i++) {
            box_add(&out[c], pos + (long)idx[i] * stride);
        }
        box_add(&out[0], out[c].lo);
        box_add(&out[0], out[c].hi);
    }
    return n;
}
