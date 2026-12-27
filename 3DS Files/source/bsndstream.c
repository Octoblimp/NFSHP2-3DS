// The speech's stream on the 3DS. See bsndstream.h.
#include "bsndstream.h"

#include <string.h>

// Sony's predictor pairs, scaled by 64 (audio_convert.py, jbstream.c).
static const int32_t kFilter[5][2] = {
    { 0, 0 }, { 60, 0 }, { 115, -52 }, { 98, -55 }, { 122, -60 },
};

void bss_decoder_reset(BssDecoder* d)
{
    memset(d, 0, sizeof *d);
}

uint32_t bss_decode(BssDecoder* d, const uint8_t* in, uint32_t frames,
                    int16_t* out)
{
    uint32_t n = 0;
    while (n < frames && !d->ended) {
        const uint8_t* f = in + n * BSS_FRAME;
        unsigned pred = f[0] >> 4, shift = f[0] & 15;
        int32_t h1 = d->hist[0], h2 = d->hist[1];
        int32_t f0, f1;
        unsigned k;

        if (f[1] == 7) {
            d->ended = true;
            break;
        }
        if (pred > 4) {
            pred = 0;                // the SPU clamps rather than faulting
        }
        f0 = kFilter[pred][0];
        f1 = kFilter[pred][1];
        for (k = 0; k < BSS_SAMPLES; k++) {
            // Low nibble first; the delta's sign is bit 15 of nibble << 12.
            int32_t v = (int16_t)(uint16_t)(((f[2 + k / 2] >> ((k & 1) * 4))
                                             & 15) << 12);
            v = (v >> shift) + ((f0 * h1 + f1 * h2 + 32) >> 6);
            if (v > 32767) {
                v = 32767;
            }
            if (v < -32768) {
                v = -32768;
            }
            h2 = h1;
            h1 = v;
            out[k] = (int16_t)v;
        }
        d->hist[0] = h1;
        d->hist[1] = h2;
        out += BSS_SAMPLES;
        n++;
        if (f[1] == 1) {
            d->ended = true;
        }
    }
    return n;
}

unsigned bss_pick(const uint32_t* pos, unsigned n, uint32_t offset)
{
    unsigned best = n, i, k;
    uint32_t least = UINT32_MAX;

    for (i = 0; i < n; i++) {
        if (pos[i] != BSS_CLOSED && pos[i] <= offset
            && (best == n || pos[i] > pos[best])) {
            best = i;
        }
    }
    for (i = 0; best == n && i < n; i++) {
        if (pos[i] == BSS_CLOSED) {
            best = i;
        }
    }
    if (best < n) {
        return best;
    }
    // Each file's distance past the nearest other at or before it; the
    // first of all has none.
    best = 0;
    for (i = 0; i < n; i++) {
        uint32_t gap = UINT32_MAX;

        for (k = 0; k < n; k++) {
            if (k != i && pos[k] <= pos[i] && pos[i] - pos[k] < gap) {
                gap = pos[i] - pos[k];
            }
        }
        if (gap < least) {
            least = gap;
            best = i;
        }
    }
    return best;
}

// -- the 3DS half ------------------------------------------------------------

#ifdef __3DS__

#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>

#include "gamedata.h"
#include "threadguard.h"

#define BSS_WAVES        24                  // 3.6 s, over the card's slowest read
#define BSS_WAVE_FRAMES  128                 // 3584 samples, 149 ms at 24 kHz
#define BSS_PREBUFFER    4                   // decoded before the first is queued
// 8 KB a read, the prebuffer's four waves in one trip to the card.
#define BSS_READ         (BSS_PREBUFFER * BSS_WAVE_FRAMES * BSS_FRAME)
#define BSS_FILES        8                   // the speech's file, open so often

typedef struct {
    int16_t*    pcm;
    ndspWaveBuf wave;
} BssWave;

typedef struct {
    LightLock      lock;
    LightEvent     wake;
    Thread         worker;
    bool           quit;
    bool           created;

    // Under the lock.
    int            ch;               // the stream's channel, -1 for none
    BsndStreamPart parts[BSND_CHAIN_MAX];
    unsigned       count, part;      // the chain, and the part being read
    // One file open several times, each left where its last part ended, so
    // the next part has a short seek from one of them (bss_pick).
    FILE*          files[BSS_FILES];
    uint32_t       pos[BSS_FILES];   // where each is, BSS_CLOSED for none
    unsigned       cur;              // the part's
    uint32_t       from;             // where it was before the part's seek
    char           filePath[256];    // what they are, kept open across parts
    uint32_t       left;             // the part's bytes not yet read
    BssDecoder     dec;
    bool           done;             // every part read and decoded
    uint8_t*       buf;
    uint32_t       bufLen, bufPos;
    BssWave        waves[BSS_WAVES];
    unsigned       head, n;          // the waves decoded and not yet heard
    unsigned       queued;           // the first of them, which ndsp has
    bool           ready;            // BSS_PREBUFFER reached since a silence
    uint64_t       silentAt;         // the silence's start, in ticks
    volatile bool  active;           // bsndstream_playing's answer
    BssStats       stats;
} BssStream;

static BssStream g_ss;

// Opens a streamed file by its disc name.
static FILE* open_card(const char* path)
{
    char rel[GAMEDATA_MAX_PATH], full[GAMEDATA_MAX_PATH];
    size_t i;
    for (i = 0; path[i] && i + 1 < sizeof rel; i++) {
        rel[i] = path[i] == '\\' ? '/' : path[i];
    }
    rel[i] = 0;
    if (path[i]) {
        return NULL;
    }
    if (strchr(rel, ':')) {
        return fopen(rel, "rb");
    }
    if (!gamedata_path(rel[0] == '/' ? rel + 1 : rel, full, sizeof full)) {
        return NULL;
    }
    return fopen(full, "rb");
}

// Under the lock: every file closed.
static void close_files(BssStream* s)
{
    for (unsigned i = 0; i < BSS_FILES; i++) {
        if (s->files[i]) {
            fclose(s->files[i]);
        }
        s->files[i] = NULL;
        s->pos[i] = BSS_CLOSED;
    }
    s->filePath[0] = 0;
}

// Under the lock: `path` at `offset` in one of the files, which is `cur`.
static bool seek_part(BssStream* s, const char* path, uint32_t offset)
{
    unsigned i;

    if (strcmp(s->filePath, path) != 0) {
        close_files(s);
        strcpy(s->filePath, path);
    }
    i = bss_pick(s->pos, BSS_FILES, offset);
    if (!s->files[i]) {
        s->files[i] = open_card(path);
        if (s->files[i]) {
            // Every read here is a large one, and stdio's own buffer would
            // read a block again at each seek.
            setvbuf(s->files[i], NULL, _IONBF, 0);
            s->pos[i] = 0;
        } else {
            // No more to be had: any that is open will do.
            for (i = 0; i < BSS_FILES && !s->files[i]; i++) {
            }
            if (i == BSS_FILES) {
                return false;
            }
        }
    }
    s->cur = i;
    s->from = s->pos[i];
    if (fseek(s->files[i], (long)offset, SEEK_SET) != 0) {
        return false;
    }
    s->pos[i] = offset;
    return true;
}

// Under the lock: the next part opened and sought, or the chain done. The
// decoder's history carries on, as the SPU's did across the IOP's chain;
// only the part's end is forgotten.
static void next_part(BssStream* s)
{
    while (s->part < s->count) {
        const BsndStreamPart* p = &s->parts[s->part++];
        if (!seek_part(s, p->path, p->offset)) {
            continue;                // a part that cannot be read is skipped
        }
        s->left = p->size ? p->size : UINT32_MAX;
        s->bufLen = s->bufPos = 0;
        s->dec.ended = false;
        s->stats.parts++;
        return;
    }
    s->done = true;
}

// Under the lock: up to `frames` frames of the chain decoded to `out`,
// moving through the parts. Returns the samples written.
static uint32_t fill(BssStream* s, int16_t* out, uint32_t frames)
{
    uint32_t n = 0;
    while (n < frames && !s->done) {
        uint32_t avail, got;

        if (s->dec.ended) {
            next_part(s);
            continue;
        }
        if (s->bufLen - s->bufPos < BSS_FRAME) {
            // A part ends at its size, or at the file's end; a frame cut
            // short by either is dropped.
            uint32_t want = s->left < BSS_READ ? s->left : BSS_READ;
            uint64_t t = svcGetSystemTick();
            size_t r = want ? fread(s->buf, 1, want, s->files[s->cur]) : 0;
            t = svcGetSystemTick() - t;
            if (t > s->stats.worstRead) {
                s->stats.worstRead = (uint32_t)t;
                s->stats.worstFrom = s->from;
                s->stats.worstTo = s->pos[s->cur];
            }
            s->pos[s->cur] += (uint32_t)r;
            s->from = s->pos[s->cur];
            s->left -= (uint32_t)r;
            s->bufLen = (uint32_t)r;
            s->bufPos = 0;
            s->stats.bytes += (uint32_t)r;
            if (r < BSS_FRAME) {
                s->dec.ended = true;
                continue;
            }
        }
        avail = (s->bufLen - s->bufPos) / BSS_FRAME;
        if (avail > frames - n) {
            avail = frames - n;
        }
        got = bss_decode(&s->dec, s->buf + s->bufPos, avail,
                         out + n * BSS_SAMPLES);
        s->bufPos += got * BSS_FRAME;
        n += got;
    }
    return n * BSS_SAMPLES;
}

// Under the lock: the decoded waves to ndsp, once there are enough of them
// to outlast a slow read, or the chain has no more. A sentence that began
// on its first wave alone had 149 ms for its next read, and the card can be
// longer than that over a texture's.
static void queue_ready(BssStream* s)
{
    if (!s->ready) {
        uint64_t t;

        if (!s->n || (s->n < BSS_PREBUFFER && !s->done)) {
            return;
        }
        s->ready = true;
        t = svcGetSystemTick() - s->silentAt;
        if (t > s->stats.worstWait) {
            s->stats.worstWait = (uint32_t)t;
        }
    }
    while (s->queued < s->n) {
        ndspChnWaveBufAdd(s->ch,
                          &s->waves[(s->head + s->queued) % BSS_WAVES].wave);
        s->queued++;
    }
}

// Under the lock: the played waves back, the next free one filled, and the
// chain over once the last of it has been heard. Whether there is another
// to fill: one at a time, so a stop waits for one read at most.
static bool pump(BssStream* s)
{
    if (s->ch < 0) {
        return false;
    }
    while (s->queued && s->waves[s->head].wave.status == NDSP_WBUF_DONE) {
        s->head = (s->head + 1) % BSS_WAVES;
        s->n--;
        s->queued--;
    }
    if (s->ready && !s->queued && !s->done) {
        // Run dry inside a sentence: one silence until there is a stock
        // again, not one for every wave.
        s->ready = false;
        s->silentAt = svcGetSystemTick();
        s->stats.gaps++;
    }
    if (s->n < BSS_WAVES && !s->done) {
        BssWave* w = &s->waves[(s->head + s->n) % BSS_WAVES];
        uint32_t got = fill(s, w->pcm, BSS_WAVE_FRAMES);
        if (got) {
            DSP_FlushDataCache(w->pcm, got * sizeof(int16_t));
            memset(&w->wave, 0, sizeof w->wave);
            w->wave.data_vaddr = w->pcm;
            w->wave.nsamples = got;
            s->stats.samples += got;
            s->n++;
        }
    }
    queue_ready(s);
    if (s->done && !s->n) {
        s->active = false;
    }
    return s->n < BSS_WAVES && !s->done;
}

// The stream's thread: keeps its buffers full until told to quit.
static void worker_main(void* arg)
{
    BssStream* s = (BssStream*)arg;
    for (;;) {
        bool more;

        LightEvent_WaitTimeout(&s->wake, threadguard_wait_ns());
        do {
            LightLock_Lock(&s->lock);
            if (s->quit) {
                LightLock_Unlock(&s->lock);
                return;
            }
            more = pump(s);
            LightLock_Unlock(&s->lock);
            if (more) {
                // Below this thread's priority, so it needs the gap: the
                // game's, waiting to stop or start something.
                svcSleepThread(50000);
            }
        } while (more);
    }
}

// Under the lock: the channel emptied and the chain let go.
static void halt(BssStream* s)
{
    if (s->ch >= 0) {
        ndspChnWaveBufClear(s->ch);
        // Let the DSP let go of the buffer it was reading.
        for (int i = 0; i < 20 && ndspChnIsPlaying(s->ch); i++) {
            svcSleepThread(1000000);
        }
    }
    // The files stay open: the next sentence is in the same one.
    s->ch = -1;
    s->count = s->part = 0;
    s->done = true;
    s->active = false;
    s->head = s->n = s->queued = 0;
    s->ready = false;
    for (int i = 0; i < BSS_WAVES; i++) {
        memset(&s->waves[i].wave, 0, sizeof s->waves[i].wave);
    }
}

bool bsndstream_init(void)
{
    BssStream* s = &g_ss;
    if (s->created) {
        return true;
    }
    memset(s, 0, sizeof *s);
    close_files(s);
    s->ch = -1;
    s->done = true;
    s->buf = (uint8_t*)malloc(BSS_READ);
    if (!s->buf) {
        return false;
    }
    for (int i = 0; i < BSS_WAVES; i++) {
        s->waves[i].pcm = (int16_t*)linearAlloc(
            BSS_WAVE_FRAMES * BSS_SAMPLES * sizeof(int16_t));
        if (!s->waves[i].pcm) {
            return false;
        }
    }
    LightLock_Init(&s->lock);
    LightEvent_Init(&s->wake, RESET_ONESHOT);
    // Above the game's thread, as the jukebox's worker is.
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    if (prio > 0x19) {
        prio--;
    }
    s->worker = threadCreate(worker_main, s, 16 << 10, prio, -2, false);
    s->created = s->worker != NULL;
    threadguard_watch("speech stream", s->worker, &s->wake);
    return s->created;
}

void bsndstream_exit(void)
{
    BssStream* s = &g_ss;
    if (s->created) {
        LightLock_Lock(&s->lock);
        s->quit = true;
        halt(s);
        LightLock_Unlock(&s->lock);
        threadguard_signal(&s->wake, "speech stream: quit");
        threadJoin(s->worker, U64_MAX);
        threadguard_forget(s->worker);
        threadFree(s->worker);
        s->worker = NULL;
        s->created = false;
    }
    close_files(s);
    for (int i = 0; i < BSS_WAVES; i++) {
        if (s->waves[i].pcm) {
            linearFree(s->waves[i].pcm);
        }
        s->waves[i].pcm = NULL;
    }
    free(s->buf);
    s->buf = NULL;
}

void bsndstream_play(unsigned ch, const BsndStreamPart* parts,
                     unsigned count, uint32_t rate)
{
    BssStream* s = &g_ss;
    if (!s->created || count == 0) {
        return;
    }
    if (count > BSND_CHAIN_MAX) {
        count = BSND_CHAIN_MAX;
    }
    LightLock_Lock(&s->lock);
    halt(s);
    // A patch's channel set-up, for PCM16 instead of DSPADPCM. The driver
    // sets the mix straight after.
    ndspChnReset(ch);
    ndspChnSetInterp(ch, NDSP_INTERP_LINEAR);
    ndspChnSetRate(ch, (float)rate);
    ndspChnSetFormat(ch, NDSP_FORMAT_MONO_PCM16);
    memcpy(s->parts, parts, count * sizeof *parts);
    s->count = count;
    s->part = 0;
    s->ch = (int)ch;
    s->done = false;
    s->active = true;
    bss_decoder_reset(&s->dec);
    s->silentAt = svcGetSystemTick();
    s->stats.plays++;
    s->dec.ended = true;             // so the worker's first fill opens part 0
    LightLock_Unlock(&s->lock);
    // The opens and the reads are the worker's, so the game's frame never
    // waits on the card; the voice counts as playing from here.
    threadguard_signal(&s->wake, "speech stream: play");
}

void bsndstream_stop(unsigned ch)
{
    BssStream* s = &g_ss;
    if (!s->created || s->ch != (int)ch) {
        return;
    }
    LightLock_Lock(&s->lock);
    if (s->ch == (int)ch) {
        halt(s);
    }
    LightLock_Unlock(&s->lock);
}

bool bsndstream_playing(unsigned ch)
{
    return g_ss.created && g_ss.ch == (int)ch && g_ss.active;
}

bool bsndstream_owns(unsigned ch)
{
    return g_ss.created && g_ss.ch == (int)ch;
}

void bsndstream_stats(BssStats* out)
{
    BssStream* s = &g_ss;
    memset(out, 0, sizeof *out);
    if (!s->created) {
        return;
    }
    // Without the lock, which the worker holds over a read: counters for
    // the log, each a word.
    *out = s->stats;
}

#endif
