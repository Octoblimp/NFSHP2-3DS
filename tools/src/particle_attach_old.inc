// attach_direct_data and target_to_screen as they were before TASKS 46's
// rewrite of 2026-12-24, for tools/particle_cuts_check.py.

static void target_to_screen(float x, float y, int targetW, int targetH,
                             float aspX, float aspY, float* sx, float* sy)
{
    float k = 400.0f / (float)targetW;

    *sx = 200.0f + (x - (float)(targetW >> 1)) * k / aspX;
    *sy = 120.0f + (y - (float)(targetH >> 1)) * k / aspY;
}

static void old_attach(void* texture, float z, void* data,
                               uint16_t qwc)
{
    TrackView*      v  = s_draw;
    eRenderTarget*  rt = s_quadTarget;
    const uint32_t* w  = (const uint32_t*)data;
    TrackTex*       t;
    TrackDeferred*  d;
    SpriteSet*      set;
    float           offX, offY;
    uint32_t        n, i;
    int             c;

    if (v == NULL || rt == NULL || texture == NULL || w == NULL) {
        return;
    }
    n = w[0] & 0x7fffu;
    if ((w[0] >> 15) != 1u || w[1] != 0xa42a4000u || w[2] != 0x42424210u
        || w[3] != 0x42u || n == 0 || qwc != n * 5u + 1u) {
        v->spritesRefused++;
        return;
    }
    if (s_numSprites + (int)n > SPRITE_MAX || s_numSpriteSets >= SPRITE_SET_MAX
        || v->numDeferred >= TRACKVIEW_MAX_DEFERRED) {
        v->spritesDropped += (int)n;
        return;
    }
    t = load_texture(v, (const TextureInfo*)texture);
    if (t == NULL || !t->valid) {
        v->spritesDropped += (int)n;
        return;
    }

    offX = GS_CENTRE - (float)(rt->ScissorW >> 1);
    offY = GS_CENTRE - (float)(rt->ScissorH >> 1);
    set        = &s_spriteSets[s_numSpriteSets];
    set->tex   = t;
    set->first = (uint16_t)(s_numSprites * 4);
    set->count = (uint16_t)n;
    for (i = 0; i < n; i++) {
        const uint32_t*  sp = w + 4 + i * 20;
        GeoRenderVertex* q  = &s_spriteCorners[(s_numSprites + (int)i) * 4];

        memset(q, 0, 4 * sizeof *q);
        for (c = 0; c < 4; c++) {
            uint32_t xyz = sp[6 + 4 * c];
            float    x   = (float)(xyz & 0xffffu) * 0.0625f - offX;
            float    y   = (float)(xyz >> 16) * 0.0625f - offY;

            target_to_screen(x, y, rt->ScissorW, rt->ScissorH,
                             rt->AspectRatioX, rt->AspectRatioY,
                             &q[c].pos[0], &q[c].pos[1]);
            q[c].pos[2] = sprite_depth(sp[7 + 4 * c]);
            memcpy(&q[c].st[0], &sp[4 + 4 * c], sizeof(float));
            memcpy(&q[c].st[1], &sp[5 + 4 * c], sizeof(float));
            q[c].colour[0] = (uint8_t)sp[2];
            q[c].colour[1] = (uint8_t)(sp[2] >> 8);
            q[c].colour[2] = (uint8_t)(sp[2] >> 16);
            q[c].colour[3] = (uint8_t)(sp[2] >> 24);
        }
    }
    s_numSprites += (int)n;

    note_use(v, t);
    d = &v->deferred[v->numDeferred++];
    memset(d, 0, sizeof *d);
    d->depth   = z;
    d->order   = t->order;
    d->sorted  = t->sorted;
    d->texUse  = t->firstUse;
    d->seq     = v->deferredSeq++;
    d->strip   = -1;
    d->sprites = (int16_t)s_numSpriteSets++;
    if (t->sorted) {
        v->deferredSorted++;
    }
}
