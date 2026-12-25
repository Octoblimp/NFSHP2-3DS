// geosolidunif -- see geosolidunif.h.

#include "geosolidunif.h"

// The matrices' lanes are read at j ^ flip: 0 for rows of x, y, z, w and 3
// for citro3d's of w, z, y, x. Everything is in locals and a row's four
// sums go side by side: the ARM11's VFP takes a new multiply each cycle but
// some eight to finish one, so a sum on its own waits at every term, and a
// value stored and read back waits again (TASKS 46). Each sum's terms are
// added in the order they always were.
static inline __attribute__((always_inline))
void model(const float projection[4][4], const float modelView[4][4],
           const float fogRow[4], const float lightVec[3],
           GeoSolidModel* out, int flip)
{
    const float ax = modelView[0][0 ^ flip], ay = modelView[0][1 ^ flip];
    const float az = modelView[0][2 ^ flip], aw = modelView[0][3 ^ flip];
    const float bx = modelView[1][0 ^ flip], by = modelView[1][1 ^ flip];
    const float bz = modelView[1][2 ^ flip], bw = modelView[1][3 ^ flip];
    const float cx = modelView[2][0 ^ flip], cy = modelView[2][1 ^ flip];
    const float cz = modelView[2][2 ^ flip], cw = modelView[2][3 ^ flip];
    const float k  = 1.0f / 127.0f;
    float       x, y, z, w;
    int         i;

    // Row i of P M', where M' is the model-view with its last row (0, 0,
    // 0, 1): the view-space position the old shader made had a w of 1. The
    // fifth is the fog's row the same way: a row vector times M'.
#pragma GCC unroll 1
    for (i = 0; i < 5; i++) {
        const float* row = i < 4 ? projection[i] : fogRow;
        const int    f   = i < 4 ? flip : 0;
        float*       o   = i < 4 ? out->mvp[i] : out->fog;
        const float  p = row[0 ^ f], q = row[1 ^ f];
        const float  r = row[2 ^ f], s = row[3 ^ f];

        x = p * ax;
        y = p * ay;
        z = p * az;
        w = p * aw;
        x += q * bx;
        y += q * by;
        z += q * bz;
        w += q * bw;
        x += r * cx;
        y += r * cy;
        z += r * cz;
        w += r * cw;
        w += s;
        o[0] = x;
        o[1] = y;
        o[2] = z;
        o[3] = w;
    }
    // L . (M n) = (L M) . n over the upper 3x3, with the normal's 1/127.
    {
        const float p = lightVec[0], q = lightVec[1], r = lightVec[2];

        x = p * ax;
        y = p * ay;
        z = p * az;
        x += q * bx;
        y += q * by;
        z += q * bz;
        x += r * cx;
        y += r * cy;
        z += r * cz;
        out->light[0] = x * k;
        out->light[1] = y * k;
        out->light[2] = z * k;
        out->light[3] = 0.0f;
    }
}

void geosolid_model(const float projection[4][4], const float modelView[4][4],
                    const float fogRow[4], const float lightVec[3],
                    GeoSolidModel* out)
{
    model(projection, modelView, fogRow, lightVec, out, 0);
}

void geosolid_model_wzyx(const float projection[4][4],
                         const float modelView[4][4], const float fogRow[4],
                         const float lightVec[3], GeoSolidModel* out)
{
    model(projection, modelView, fogRow, lightVec, out, 3);
}

void geosolid_colours(float r, float g, float b, float ambient,
                      float lightClr[4], float ambientClr[4])
{
    const float k = 1.0f / 255.0f;

    lightClr[0]   = r * k;
    lightClr[1]   = g * k;
    lightClr[2]   = b * k;
    lightClr[3]   = 0.0f;
    ambientClr[0] = ambient * k;
    ambientClr[1] = ambient * k;
    ambientClr[2] = ambient * k;
    ambientClr[3] = k;
}
