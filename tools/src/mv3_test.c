// Harness for tools/mv3_check.py: runs the checker's scenarios on mv3.c and
// avimovie.c and prints what the model prints from retail's own code. See
// the checker's docstring for the scenarios.
//
//     mv3_test scenarios.txt > out.txt

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "avimovie.h"
#include "bsnd.h"
#include "mv3.h"

// ------------------------------------------------------------ helpers

static uint32_t crc_table[256];

static uint32_t crc32(const uint8_t* p, size_t n)
{
    uint32_t c = 0xffffffffu;
    size_t i;
    if (!crc_table[1]) {
        uint32_t k, j;
        for (k = 0; k < 256; k++) {
            uint32_t v = k;
            for (j = 0; j < 8; j++) v = (v & 1) ? 0xedb88320u ^ (v >> 1) : v >> 1;
            crc_table[k] = v;
        }
    }
    for (i = 0; i < n; i++) c = crc_table[(c ^ p[i]) & 0xff] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

static size_t unhex(const char* s, uint8_t* out, size_t cap)
{
    size_t n = 0;
    while (s[0] && s[1] && n < cap) {
        unsigned v;
        if (sscanf(s, "%2x", &v) != 1) break;
        out[n++] = (uint8_t)v;
        s += 2;
    }
    return n;
}

static void put_hex(const uint8_t* p, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) printf("%02x", p[i]);
}

static char* tok(char** s)
{
    char* p = *s;
    char* start;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) { *s = p; return NULL; }
    start = p;
    while (*p && *p != ' ' && *p != '\t') p++;
    if (*p) *p++ = 0;
    *s = p;
    return start;
}

static uint8_t* read_file_part(const char* path, long off, size_t n)
{
    FILE* f = fopen(path, "rb");
    uint8_t* b;
    if (!f) return NULL;
    b = (uint8_t*)malloc(n ? n : 1);
    if (fseek(f, off, SEEK_SET) != 0 || fread(b, 1, n, f) != n) {
        free(b);
        b = NULL;
    }
    fclose(f);
    return b;
}

// ------------------------------------------------------------ the scenarios

static void do_table(void)
{
    const uint8_t* t = mv3_decode_table();
    int i;
    for (i = 0; i < 8; i++) {
        printf("table %d ", i);
        put_hex(t + i * 128, 128);
        printf("\n");
    }
}

static void do_quant(char* s)
{
    static Mv3Codec m;
    int q = atoi(tok(&s)), d = atoi(tok(&s)), t, i;
    mv3_init_idct_tables(&m, q, d);
    for (t = 0; t < 4; t++) {
        printf("quant %d %d %d", q, d, t);
        for (i = 0; i < 64; i++) printf(" %d", m.quant[t][i]);
        printf("\n");
    }
}

static uint8_t data[1 << 16];

static void do_bits(char* s)
{
    size_t n = unhex(tok(&s), data, sizeof(data));
    Mv3Bits b;
    char* w;
    mv3_bits_init(&b, data, data + n);
    printf("bits");
    while ((w = tok(&s)) != NULL) printf(" %08x", (unsigned)mv3_get_bits(&b, (unsigned)atoi(w)));
    printf(" | %08x %u %u\n", (unsigned)b.accum, (unsigned)b.count,
           (unsigned)(b.p - data));
}

static void do_huff(char* s)
{
    static int16_t out[4096 + 80];
    size_t n = unhex(tok(&s), data, sizeof(data));
    uint32_t count = (uint32_t)atoi(tok(&s)), i;
    Mv3Bits b;
    for (i = 0; i < count + 72; i++) out[i] = 0x5555;
    mv3_bits_init(&b, data, data + n);
    mv3_decompress(&b, out, count);
    printf("huff %u", (unsigned)count);
    for (i = 0; i < count + 72; i++) printf(" %d", out[i]);
    printf(" | %08x %u %u\n", (unsigned)b.accum, (unsigned)b.count,
           (unsigned)(b.p - data));
}

// The decoder's own way through a block, which has to give what the retail
// shaped one left in `want`. Kind 4 is the scanned block, type 3.
static void check_block(int kind, const int16_t* c, const int16_t* q,
                        const uint8_t* before, const uint8_t* want, int add)
{
    uint8_t dst[8 * 16];
    if (kind != 1 && kind != 2 && kind != 4) return;
    memcpy(dst, before, sizeof(dst));
    mv3_block(c, q, dst, 16, kind == 4 ? 3 : kind, add);
    if (memcmp(dst, want, sizeof(dst)) != 0)
        printf("mv3_block differs: kind %d add %d\n", kind, add);
}

static uint32_t s_rand = 1;
static uint32_t rnd(void)
{
    s_rand ^= s_rand << 13;
    s_rand ^= s_rand >> 17;
    return s_rand ^= s_rand << 5;
}

// `n` random blocks both ways, of every size of coefficient and quantiser,
// past what retail's clamp table covers too; and as many reads up to a
// buffer's end, past which every bit has to be 0. Prints how many were wrong.
static void do_blocks(char* s)
{
    long n = atol(tok(&s)), k, bad = 0;
    uint32_t misses = mv3_clamp_misses;

    for (k = 0; k < n; k++) {
        int16_t c[64] = { 0 }, q[64];
        uint8_t a[128], b[128], bytes[12];
        int live = rnd() % 4 ? rnd() % 14 : rnd() % 65, i;
        int amp = 1 << rnd() % 16, qa = 1 << rnd() % 11, wild = rnd() % 64 == 0;
        int type = 1 + (int)(k % 3), add = rnd() & 1, len = 1 + rnd() % 8;
        Mv3Bits r;

        for (i = 0; i < 64; i++) q[i] = (int16_t)(wild ? rnd() : 1 + rnd() % qa);
        for (i = 0; i < live; i++)
            c[(rnd() % 4 ? rnd() % (live + 1) : rnd()) & 63] =
                (int16_t)(rnd() % (2 * amp) - amp);
        for (i = 0; i < 128; i++) a[i] = b[i] = (uint8_t)rnd();
        if (type == 1)      (add ? mv3_idct1_add : mv3_idct1)(c, q, a, 16);
        else if (type == 2) (add ? mv3_idct4_add : mv3_idct4)(c, q, a, 16);
        else (add ? mv3_idct_add_zigzag : mv3_idct_zigzag)(c, q, a, 16);
        mv3_block(c, q, b, 16, type, add);
        if (memcmp(a, b, sizeof(a)) != 0) bad++;

        for (i = 0; i < 12; i++) bytes[i] = (uint8_t)rnd() | 1;
        mv3_bits_init(&r, bytes, bytes + len);
        for (i = 0; i < 10; i++) {
            uint32_t want = i < len ? bytes[i] : 0;
            if (mv3_get_bits(&r, 8) != want) bad++;
        }
    }
    mv3_clamp_misses = misses;
    printf("blocks %ld wrong %ld\n", n, bad);
}

static void do_idct(char* s)
{
    int kind = atoi(tok(&s)), i;
    int16_t q[64], c[64];
    uint8_t dst[8 * 16], before[8 * 16];
    for (i = 0; i < 64; i++) q[i] = (int16_t)atoi(tok(&s));
    for (i = 0; i < 64; i++) c[i] = (int16_t)atoi(tok(&s));
    memset(dst, 0x5a, sizeof(dst));
    memcpy(before, dst, sizeof(dst));
    switch (kind) {
    case 0: mv3_idct_zero(dst, 16); break;
    case 1: mv3_idct1(c, q, dst, 16); break;
    case 2: mv3_idct4(c, q, dst, 16); break;
    case 3: mv3_idct(c, q, dst, 16); break;
    default: mv3_idct_zigzag(c, q, dst, 16); break;
    }
    check_block(kind, c, q, before, dst, 0);
    printf("idct %d ", kind);
    put_hex(dst, sizeof(dst));
    printf("\n");
}

// The IDCTAdds, onto the 8x8 block (stride 16) the command gives.
static void do_idctadd(char* s)
{
    int kind = atoi(tok(&s)), i;
    int16_t q[64], c[64];
    uint8_t dst[8 * 16], before[8 * 16];
    memset(dst, 0, sizeof(dst));
    unhex(tok(&s), dst, sizeof(dst));
    memcpy(before, dst, sizeof(dst));
    for (i = 0; i < 64; i++) q[i] = (int16_t)atoi(tok(&s));
    for (i = 0; i < 64; i++) c[i] = (int16_t)atoi(tok(&s));
    switch (kind) {
    case 1: mv3_idct1_add(c, q, dst, 16); break;
    case 2: mv3_idct4_add(c, q, dst, 16); break;
    case 3: mv3_idct_add(c, q, dst, 16); break;
    default: mv3_idct_add_zigzag(c, q, dst, 16); break;
    }
    check_block(kind, c, q, before, dst, 1);
    printf("idctadd %d ", kind);
    put_hex(dst, sizeof(dst));
    printf("\n");
}

// The checker's fill for a plane allocation: a 32-bit LCG's bits 16..23.
static void lcg_fill(uint8_t* p, size_t n, uint32_t seed)
{
    size_t i;
    for (i = 0; i < n; i++) {
        seed = seed * 1103515245u + 12345u;
        p[i] = (uint8_t)(seed >> 16);
    }
}

// One motion copy: the previous frame's allocation filled from `seed`, the
// current one from seed + 1, vector 0 set, then macroblock (x, y) copied
// into the current planes where ToImage would put it.
static void do_copy(char* s)
{
    int w = atoi(tok(&s)), h = atoi(tok(&s));
    uint32_t seed = (uint32_t)strtoul(tok(&s), NULL, 10);
    int x = atoi(tok(&s)), y = atoi(tok(&s));
    int dx = atoi(tok(&s)), dy = atoi(tok(&s)), cw = w / 2, r;
    uint8_t *py, *pu, *pv;
    Mv3Codec m;

    if (mv3_init(&m, w, h) != MV3_OK) {
        printf("copy error\n");
        return;
    }
    lcg_fill(m.prevPlanes, m.allocSize, seed);
    lcg_fill(m.planes, m.allocSize, seed + 1);
    m.vects[0] = (int16_t)dx;
    m.vects[1] = (int16_t)dy;
    py = m.y + (size_t)y * w + x;
    pu = m.u + (size_t)(y / 2) * cw + x / 2;
    pv = m.v + (size_t)(y / 2) * cw + x / 2;
    mv3_copy_misses = 0;
    mv3_copy_prev(&m, x, y, py, pu, pv, 0);
    printf("copy ");
    for (r = 0; r < 16; r++) put_hex(py + (size_t)r * w, 16);
    printf(" ");
    for (r = 0; r < 8; r++) put_hex(pu + (size_t)r * cw, 8);
    printf(" ");
    for (r = 0; r < 8; r++) put_hex(pv + (size_t)r * cw, 8);
    printf(" misses %u\n", (unsigned)mv3_copy_misses);
    mv3_free(&m);
}

// A movie's `n` frames from frame `skip` (0 if not given), decoded in order
// by a fresh codec, as an inter movie has to be: each frame's planes as
// CRCs.
static void do_seq(char* s)
{
    const char* path = tok(&s);
    int n = atoi(tok(&s)), i = 0;
    char* k = tok(&s);
    int skip = k ? atoi(k) : 0;
    FILE* f = fopen(path, "rb");
    uint8_t* buf = NULL;
    uint32_t cap = 0, pos;
    AviInfo in;
    AviChunk c;
    Mv3Codec m;

    if (!f || !avi_parse(f, &in)
        || mv3_init(&m, (int)in.width, (int)in.height) != MV3_OK) {
        printf("seq none\n");
        if (f) fclose(f);
        return;
    }
    pos = in.moviStart;
    while (i < n && avi_next_chunk(f, &in, &pos, &c)) {
        size_t ys = (size_t)m.width * m.height, cs = ys / 4;
        int rc;
        if (avi_chunk_stream(c.tag) != in.videoStream) continue;
        if (skip > 0) {
            skip--;
            continue;
        }
        if (c.size > cap) {
            cap = c.size;
            buf = (uint8_t*)realloc(buf, cap);
        }
        if (fseek(f, (long)c.offset, SEEK_SET) != 0
            || fread(buf, 1, c.size, f) != c.size) {
            printf("seq short\n");
            break;
        }
        mv3_clamp_misses = 0;
        mv3_copy_misses = 0;
        rc = mv3_decode(&m, buf, c.size);
        printf("seq %d %d %08x %08x %08x misses %u %u\n", i, rc,
               (unsigned)crc32(m.y, ys), (unsigned)crc32(m.u, cs),
               (unsigned)crc32(m.v, cs), (unsigned)mv3_clamp_misses,
               (unsigned)mv3_copy_misses);
        i++;
    }
    printf("seq end %d\n", i);
    mv3_free(&m);
    free(buf);
    fclose(f);
}

static void do_yuv(char* s)
{
    static uint8_t planes[3][1 << 14];
    static uint8_t rgba[1 << 16], back[1 << 16];
    static uint32_t tex[1 << 14];
    Mv3Codec m;
    int w = atoi(tok(&s)), h = atoi(tok(&s)), flip = atoi(tok(&s));
    int tw = 8, th, x, y;
    memset(&m, 0, sizeof(m));
    unhex(tok(&s), planes[0], sizeof(planes[0]));
    unhex(tok(&s), planes[1], sizeof(planes[1]));
    unhex(tok(&s), planes[2], sizeof(planes[2]));
    m.width = w;
    m.height = h;
    m.y = planes[0];
    m.u = planes[1];
    m.v = planes[2];
    mv3_to_rgba(&m, rgba, flip);
    printf("yuv %d %d %d ", w, h, flip);
    put_hex(rgba, (size_t)w * h * 4);
    printf("\n");
    if (!flip) return;

    // The texture layout, read back into rows: the same pixels as flip 1.
    while (tw < w) tw *= 2;
    th = (h + 7) & ~7;
    memset(tex, 0, sizeof(uint32_t) * (size_t)tw * th);
    mv3_to_tiled_rgba8(&m, tex, tw);
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            uint32_t t = tex[((y >> 3) * (tw >> 3) + (x >> 3)) * 64
                             + ((x & 1) | (y & 1) << 1 | (x & 2) << 1
                                | (y & 2) << 2 | (x & 4) << 2 | (y & 4) << 3)];
            uint8_t* d = back + ((size_t)y * w + x) * 4;
            d[0] = (uint8_t)(t >> 24);
            d[1] = (uint8_t)(t >> 16);
            d[2] = (uint8_t)(t >> 8);
            d[3] = (uint8_t)t;
        }
    printf("tiled %d %d ", w, h);
    put_hex(back, (size_t)w * h * 4);
    printf("\n");
}

static void do_frame(char* s)
{
    const char* path = tok(&s);
    long off = atol(tok(&s));
    size_t n = (size_t)atol(tok(&s));
    int w = atoi(tok(&s)), h = atoi(tok(&s)), rc, x, y, tw = 8;
    uint8_t* frame = read_file_part(path, off, n);
    uint8_t* rgba = (uint8_t*)malloc((size_t)w * h * 4);
    uint8_t* back = (uint8_t*)malloc((size_t)w * h * 4);
    uint32_t* tex;
    Mv3Codec m;

    while (tw < w) tw *= 2;
    tex = (uint32_t*)calloc((size_t)tw * h, 4);
    if (!frame || mv3_init(&m, w, h) != MV3_OK) {
        printf("frame error\n");
        return;
    }
    mv3_clamp_misses = 0;
    rc = mv3_decode(&m, frame, n);
    mv3_to_rgba(&m, rgba, 1);
    mv3_to_tiled_rgba8(&m, tex, tw);
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            uint32_t t = tex[((y >> 3) * (tw >> 3) + (x >> 3)) * 64
                             + ((x & 1) | (y & 1) << 1 | (x & 2) << 1
                                | (y & 2) << 2 | (x & 4) << 2 | (y & 4) << 3)];
            uint8_t* d = back + ((size_t)y * w + x) * 4;
            d[0] = (uint8_t)(t >> 24);
            d[1] = (uint8_t)(t >> 16);
            d[2] = (uint8_t)(t >> 8);
            d[3] = (uint8_t)t;
        }
    printf("frame %d %08x %08x misses %u\n", rc,
           (unsigned)crc32(rgba, (size_t)w * h * 4),
           (unsigned)crc32(back, (size_t)w * h * 4), (unsigned)mv3_clamp_misses);
    mv3_free(&m);
    free(frame);
    free(rgba);
    free(back);
    free(tex);
}

static void tag_str(uint32_t t, char* out)
{
    int i;
    for (i = 0; i < 4; i++) {
        char c = (char)(t >> (8 * i));
        out[i] = (c > ' ' && c < 127) ? c : '.';
    }
    out[4] = 0;
}

static void do_avi(char* s)
{
    const char* path = tok(&s);
    FILE* f = fopen(path, "rb");
    AviInfo in;
    AviChunk c;
    uint32_t pos;
    char t[5];
    if (!f || !avi_parse(f, &in)) {
        printf("avi none\n");
        if (f) fclose(f);
        return;
    }
    tag_str(in.videoCodec, t);
    printf("avi %u %u %d %s %u %u %u | %u %u %u %u | %d %d %u %u\n",
           (unsigned)in.width, (unsigned)in.height, (int)in.bmpHeight, t,
           (unsigned)in.scale, (unsigned)in.rate, (unsigned)in.frames,
           in.audioFormat, in.audioChannels, in.audioBits,
           (unsigned)in.audioRate, in.videoStream, in.audioStream,
           (unsigned)in.moviStart, (unsigned)in.moviEnd);
    pos = in.moviStart;
    while (avi_next_chunk(f, &in, &pos, &c)) {
        tag_str(c.tag, t);
        printf("c %s %d %u %u\n", t, avi_chunk_stream(c.tag),
               (unsigned)c.offset, (unsigned)c.size);
    }
    printf("avi end %u\n", (unsigned)pos);
    fclose(f);
}

static void on_audio(void* user, FILE* f, const AviChunk* c)
{
    (void)user;
    (void)f;
    printf("a %u %u\n", (unsigned)c->offset, (unsigned)c->size);
}

static void do_pace(char* s)
{
    const char* path = tok(&s);
    AviMovie m;
    char* w;
    if (!avimovie_open(&m, path)) {
        printf("pace none\n");
        return;
    }
    m.audio = on_audio;
    printf("pace %.6f\n", avimovie_duration(&m));
    while ((w = tok(&s)) != NULL) {
        double t = strtod(w, NULL);
        uint32_t target = avimovie_frame_at(&m, t);
        int changed = avimovie_advance(&m, target);
        printf("t %s %u %d %d %u %u %u %d %d %d\n", w, (unsigned)target,
               changed, (int)m.shown, (unsigned)m.decoded, (unsigned)m.skipped,
               (unsigned)m.nextFrame, m.ended, m.error, avimovie_done(&m));
    }
    avimovie_close(&m);
}

// The menus' pacing: avimovie_step at each time, given in vblanks since the
// first call, at PAL's 50 a second -- the unit retail's clock counts in.
static void do_step(char* s)
{
    const char* path = tok(&s);
    AviMovie m;
    char* w;
    if (!avimovie_open(&m, path)) {
        printf("step none\n");
        return;
    }
    m.audio = on_audio;
    while ((w = tok(&s)) != NULL) {
        uint32_t target = avimovie_frame_at(&m, strtod(w, NULL) / 50.0);
        bool changed;
        int r = avimovie_step(&m, target, &changed);
        printf("s %s %d %d %d %u\n", w, r, (int)changed, (int)m.shown,
               (unsigned)m.decoded);
    }
    avimovie_close(&m);
}

// The sound: after every push, pull with each of `pulls` in turn for as
// long as anything is ready, and say what came out. The PCM goes into one
// running CRC, left and right interleaved, as the host lays int16 out
// (little-endian, like the 3DS).
typedef struct {
    AviSound snd;
    uint32_t pulls[64];
    int      npulls, next;
    uint32_t samples, crc;
    int16_t  pcm[AVISOUND_FRAMES * AVISOUND_SAMPLES * 2];
} SndRun;

static uint32_t crc_more(uint32_t crc, const uint8_t* p, size_t n)
{
    // crc32() above, carried across calls.
    uint32_t c = crc ^ 0xffffffffu;
    size_t i;
    crc32(p, 0);
    for (i = 0; i < n; i++) c = crc_table[(c ^ p[i]) & 0xff] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

static void snd_drain(SndRun* r)
{
    uint32_t got = 0, ready = avisound_ready(&r->snd);
    while (avisound_ready(&r->snd)) {
        uint32_t want = r->pulls[r->next++ % r->npulls], n;
        if (want > AVISOUND_FRAMES) want = AVISOUND_FRAMES;
        n = avisound_pull(&r->snd, r->pcm, want);
        r->crc = crc_more(r->crc, (const uint8_t*)r->pcm, (size_t)n * 4);
        got += n;
        if (want && !n) {
            // ready said yes and pull said no: say so rather than spin.
            printf("stuck %u\n", (unsigned)avisound_ready(&r->snd));
            break;
        }
    }
    r->samples += got;
    printf("s %u %u %u %u %u\n", (unsigned)r->snd.pushed, (unsigned)ready,
           (unsigned)r->snd.len, (unsigned)r->snd.frame, (unsigned)got);
}

static void snd_end(SndRun* r)
{
    printf("snd end %u %u %u %u %08x\n", (unsigned)r->snd.pushed,
           (unsigned)r->snd.len, (unsigned)r->snd.frame, (unsigned)r->samples,
           (unsigned)r->crc);
    avisound_free(&r->snd);
}

// The pull sizes, after a "/".
static int snd_pulls(SndRun* r, char* s)
{
    char* w;
    memset(r, 0, sizeof(*r));
    while ((w = tok(&s)) != NULL && r->npulls < 64)
        if (strcmp(w, "/")) r->pulls[r->npulls++] = (uint32_t)strtoul(w, NULL, 10);
    return r->npulls;
}

static void do_snd(char* s)
{
    static SndRun r;
    const char* path = tok(&s);
    char* slash = strstr(s, " / ");
    uint32_t sizes[256];
    int nsizes = 0, k = 0;
    FILE* f;
    uint8_t* buf;
    long len;
    char* w;

    if (!slash) { printf("snd none\n"); return; }
    *slash = 0;
    while ((w = tok(&s)) != NULL && nsizes < 256)
        sizes[nsizes++] = (uint32_t)strtoul(w, NULL, 10);
    if (!snd_pulls(&r, slash + 3) || !nsizes || !(f = fopen(path, "rb"))) {
        printf("snd none\n");
        return;
    }
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    buf = read_file_part(path, 0, (size_t)len);
    fclose(f);
    if (!buf) { printf("snd none\n"); return; }
    for (long at = 0; at < len; k++) {
        uint32_t n = sizes[k % nsizes];
        if (n > (uint32_t)(len - at)) n = (uint32_t)(len - at);
        if (!avisound_push(&r.snd, buf + at, n)) { printf("snd push failed\n"); break; }
        at += n;
        snd_drain(&r);
    }
    free(buf);
    snd_end(&r);
}

static void on_movie_sound(void* user, FILE* f, const AviChunk* c)
{
    SndRun* r = (SndRun*)user;
    if (!avisound_read(&r->snd, f, c)) printf("snd read failed\n");
    snd_drain(r);
}

static void do_movsnd(char* s)
{
    static SndRun r;
    const char* path = tok(&s);
    AviMovie m;
    if (!snd_pulls(&r, s) || !avimovie_open(&m, path)) {
        printf("snd none\n");
        return;
    }
    m.audio = on_movie_sound;
    m.audioUser = &r;
    while (!avimovie_done(&m)) avimovie_advance(&m, m.info.frames);
    avimovie_close(&m);
    snd_end(&r);
}

static void do_rate(void)
{
    printf("rate %u %u %u\n", (unsigned)AVISOUND_RATE,
           (unsigned)bsnd_hz_to_spu(AVISOUND_RATE), (unsigned)avisound_rate_hz());
}

int main(int argc, char** argv)
{
    static char line[1 << 20];
    FILE* f;
    if (argc < 2 || !(f = fopen(argv[1], "r"))) {
        fprintf(stderr, "usage: mv3_test scenarios.txt\n");
        return 2;
    }
    while (fgets(line, sizeof(line), f)) {
        char* s = line;
        char* cmd;
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        cmd = tok(&s);
        if (!cmd) continue;
        if (!strcmp(cmd, "table")) do_table();
        else if (!strcmp(cmd, "quant")) do_quant(s);
        else if (!strcmp(cmd, "bits")) do_bits(s);
        else if (!strcmp(cmd, "huff")) do_huff(s);
        else if (!strcmp(cmd, "idct")) do_idct(s);
        else if (!strcmp(cmd, "idctadd")) do_idctadd(s);
        else if (!strcmp(cmd, "blocks")) do_blocks(s);
        else if (!strcmp(cmd, "copy")) do_copy(s);
        else if (!strcmp(cmd, "seq")) do_seq(s);
        else if (!strcmp(cmd, "yuv")) do_yuv(s);
        else if (!strcmp(cmd, "frame")) do_frame(s);
        else if (!strcmp(cmd, "avi")) do_avi(s);
        else if (!strcmp(cmd, "pace")) do_pace(s);
        else if (!strcmp(cmd, "step")) do_step(s);
        else if (!strcmp(cmd, "snd")) do_snd(s);
        else if (!strcmp(cmd, "movsnd")) do_movsnd(s);
        else if (!strcmp(cmd, "rate")) do_rate();
        else printf("unknown %s\n", cmd);
        fflush(stdout);
    }
    fclose(f);
    return 0;
}
