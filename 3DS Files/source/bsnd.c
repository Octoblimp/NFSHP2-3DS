#include "bsnd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The port of bDriverPS2.o. Every function below names the address it came
// from; docs/formats/sound-driver.md is the writeup and tools/bsnd_check.py is
// the differ. Nothing here includes <3ds.h> -- the ndsp half is at the bottom,
// behind __3DS__, and is the only code in this file no checker can reach.

// -- units -------------------------------------------------------------------

// The EE's `sra` of a signed product, which truncates toward zero only because
// GetPanFromAzimuth adds (1 << 14) - 1 to a negative numerator first.
static int32_t trunc14(int32_t x)
{
    return (x < 0 ? x + 16383 : x) >> 14;
}

uint32_t bsnd_hz_to_spu(uint32_t hz)
{
    // SOUND_HzToSPU, 0x002528b8: (hz << 12) / 48000, unsigned, truncating.
    return (uint32_t)(((uint64_t)hz << 12) / 48000u);
}

uint32_t bsnd_spu_to_hz(uint32_t spu)
{
    // The other way, which the SPU did in hardware and ndsp needs spelled
    // out. 22050 Hz becomes 1881 and comes back 22042: eight hertz flat, a
    // little over half a cent, and audible only next to the original. What is
    // not acceptable is skipping the round trip, because then the port and
    // the disc would be a different distance apart on every patch.
    return (uint32_t)(((uint64_t)spu * 48000u) >> 12);
}

int8_t bsnd_pan_from_azimuth(uint16_t azimuth)
{
    // GetPanFromAzimuth, 0x0024f688. Four quadrants, each a truncating scale
    // of the distance from the nearest of ahead/behind onto +-127. Note that
    // behind (0x8000) comes out centred, not reversed: this is a pan, and a
    // stereo pair cannot say "behind".
    int32_t az = azimuth;
    if (azimuth <= 0x4000) return (int8_t)trunc14(az * 127);
    if (azimuth > 0xbfff)  return (int8_t)trunc14((0x10000 - az) * -127);
    if ((int16_t)azimuth < 0) return (int8_t)trunc14((az - 0x8000) * -127);
    return (int8_t)trunc14((0x8000 - az) * 127);
}

uint16_t bsnd_azimuth_from_pan(int8_t pan)
{
    // GetAzimuthFromPan, 0x0024f7e0. The constant is the float32 of 16384/127
    // (0x003222f4, and its negation next to it), and both multiplies are
    // mul.s: computed in double instead, pan 127 comes out 16383.99993 and
    // truncates to 16383 rather than rounding up inside the float to 16384.
    // cvt.w.s truncates because the EE runtime leaves FCR31 in chop mode,
    // which is what makes a C cast mean what C says it means.
    const float k = 129.00787353515625f;
    float f = (pan >= 0) ? (float)pan * k : 65536.0f - (float)pan * -k;
    return (uint16_t)(int32_t)f;
}

// The left and right volumes of a volume and a pan from -127 to 127.
void bsnd_volumes_from_pan(const BsndDriver* d, uint16_t* left, uint16_t* right,
                           uint16_t volume, int8_t pan)
{
    // GetVolumesFromPan, 0x0024d928. One table, read from both ends, and a
    // 32-bit product shifted down by the table's 14 fractional bits. Mono and
    // "not initialised yet" both collapse the pan (0x0024d94c).
    int32_t idx;
    if (d->mode < BSND_MODE_STEREO) pan = 0;

    // The original does not clamp, so pan -128 reads bsnd_pan_table[-1]: two
    // bytes of whatever the linker put below 0x00317d00. It never happens,
    // because GetPanFromAzimuth cannot return -128 and bSnd_VoicePlay turns a
    // -128 argument into the patch's own pan before it gets here -- but a
    // caller that got it wrong would read out of bounds rather than be told.
    // The port clamps. docs/formats/sound-driver.md records the divergence.
    if (pan < -127) pan = -127;

    idx = pan + 127;
    *left  = (uint16_t)(((int32_t)volume * bsnd_pan_table[idx]) >> 14);
    *right = (uint16_t)(((int32_t)volume * bsnd_pan_table[254 - idx]) >> 14);
}

int bsnd_find_free_channels(const BsndDriver* d, unsigned first, unsigned last,
                            unsigned count)
{
    // SOUND_FindFreeSPUChannels, 0x002520c0. A run of adjacent channels, not
    // any `count` of them: a stereo patch is two SPU voices and the low driver
    // addressed them as `voice` and `voice + 1`. Scanning backwards when
    // last < first is in the original and the engine never asks for it.
    int step, i, run = 0;

    if (first >= d->voices) return -2;
    if (last >= d->voices) return -3;
    step = (last < first) ? -1 : 1;

    for (i = (int)first; i != (int)last + step; i += step) {
        // Free means key status 0 and nothing else. The original also accepts
        // status 1 when its `allowLocked` argument is set, but bSnd_VoicePlay
        // passes false (0x00248dc8) and no code on this disc ever writes a 1.
        if (d->lock[i] == 0 && d->key[i] == BSND_KEY_OFF) {
            if ((unsigned)++run == count)
                return (step > 0) ? i + 1 - (int)count : i;
        } else {
            run = 0;
        }
    }
    return -1;
}

// -- driver ------------------------------------------------------------------

static void* host_alloc(size_t n) { return malloc(n); }
static void  host_free(void* p)   { free(p); }

// Sets the driver up, with its voices and where its sound goes.
void bsnd_init(BsndDriver* d, const BsndSink* sink, unsigned voices)
{
    unsigned i;
    memset(d, 0, sizeof(*d));
    d->sink = sink;
    d->alloc = host_alloc;
    d->release = host_free;
    d->voices = (voices && voices <= BSND_PS2_VOICES) ? voices : BSND_MAX_VOICES;
    // bSnd_Initialize ends with bSnd_SetStereo (0x00246028).
    d->mode = BSND_MODE_STEREO;
    d->streamVoice = -1;
    for (i = 0; i < BSND_PS2_VOICES; i++) {
        d->voice[i].streamChannel = -1;
        d->voice[i].patch = BSND_PATCH_NONE;
    }
}

// Stops every voice and frees every bank.
void bsnd_close(BsndDriver* d)
{
    unsigned i;
    for (i = 0; i < d->voices; i++) bsnd_voice_stop(d, (uint16_t)i);
    for (i = 0; i < BSND_MAX_BANKS; i++)
        if (d->bankSlot[i].used) {
            if (d->bankSlot[i].image) d->release(d->bankSlot[i].image);
            memset(&d->bankSlot[i], 0, sizeof(d->bankSlot[i]));
        }
    d->patchCount = 0;
}

#ifdef __3DS__
static void hw_output_mode(uint8_t mode);
#endif

// Sets mono, stereo or surround.
void bsnd_set_mode(BsndDriver* d, uint8_t mode)
{
    // bSnd_SetMono/SetStereo/SetPrologic store the mode and leave the rest
    // to the IOP. The 3DS mixer has the three outputs its System Settings
    // offer, so the port picks the one each mode means; Dolby Pro Logic II
    // has no decoder on the other end and plays as the console's Surround.
    d->mode = mode;
#ifdef __3DS__
    if (d->sink) hw_output_mode(mode);
#endif
}

void bsnd_set_load_path(BsndDriver* d, const char* path)
{
    // bSnd_SetLoadPath, 0x00246c70.
    size_t n = path ? strlen(path) : 0;
    if (n >= sizeof(d->path)) n = sizeof(d->path) - 1;
    if (n) memcpy(d->path, path, n);
    d->path[n] = 0;
}

// -- banks -------------------------------------------------------------------

static int slot_of(const BsndDriver* d, const char* name)
{
    // FindBank, 0x0024e820, by hash rather than by strcmp.
    uint32_t h = bchunk_hash(name);
    int i;
    for (i = 0; i < BSND_MAX_BANKS; i++)
        if (d->bankSlot[i].used && d->bankSlot[i].hash == h) return i;
    return -1;
}

bool bsnd_bank_loaded(const BsndDriver* d, const char* name)
{
    return slot_of(d, name) >= 0;   // bSnd_GetIsBankLoaded, 0x002477c0
}

bool bsnd_bank_register(BsndDriver* d, const char* name, uint8_t* image,
                        size_t size, bool owned)
{
    int i;
    BsndBankSlot* s;

    if (!name || !image) return false;
    if (slot_of(d, name) >= 0) return true;      // already loaded, as bSnd does

    for (i = 0; i < BSND_MAX_BANKS; i++)
        if (!d->bankSlot[i].used) break;
    if (i == BSND_MAX_BANKS) return false;

    s = &d->bankSlot[i];
    if (!sndbank_open(&s->bank, image, size)) return false;

    s->image = owned ? image : NULL;
    s->hash = bchunk_hash(name);
    // SOUND_BANK_INFO::StartPatch/EndPatch: patch ids run flat across every
    // loaded bank, so an id survives a lookup in one bank being used against
    // the table in another. Unloading does not compact them -- see
    // bsnd_bank_unload.
    s->first = d->patchCount;
    s->count = (uint16_t)s->bank.count;
    s->used = true;
    d->patchCount = (uint16_t)(d->patchCount + s->count);
    if (d->registered) d->registered(image, size);
    return true;
}

bool bsnd_bank_load(BsndDriver* d, const char* name)
{
    // bSnd_BankLoad, 0x00246d68. The disc read an .MSH into main RAM and DMA'd
    // the .MSB into SPU RAM; here one .SBK holds both halves and the DSP reads
    // it in place, so the whole load is an fread into a buffer the DSP can see.
    char file[sizeof(d->path) + 32];
    FILE* f;
    long size;
    uint8_t* buf;

    if (!name) return false;
    if (slot_of(d, name) >= 0) return true;
    if (snprintf(file, sizeof(file), "%s/%s.SBK", d->path, name) < 0)
        return false;

    f = fopen(file, "rb");
    if (!f) return false;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return false; }
    size = ftell(f);
    if (size <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return false; }

    buf = (uint8_t*)d->alloc((size_t)size);
    if (!buf) { fclose(f); return false; }
    if (fread(buf, 1, (size_t)size, f) != (size_t)size) {
        fclose(f);
        d->release(buf);
        return false;
    }
    fclose(f);

    if (!bsnd_bank_register(d, name, buf, (size_t)size, true)) {
        d->release(buf);
        return false;
    }
    return true;
}

bool bsnd_bank_unload(BsndDriver* d, const char* name)
{
    // bSnd_BankUnload, 0x00247410, which also stops every voice the bank owns
    // -- ClearBank at 0x0024e428 walks the voice table doing exactly this,
    // because the samples are about to stop existing.
    int i = slot_of(d, name);
    unsigned v;
    BsndBankSlot* s;

    if (i < 0) return false;
    s = &d->bankSlot[i];

    for (v = 0; v < d->voices; v++) {
        uint16_t p = d->voice[v].patch;
        if (p != BSND_PATCH_NONE && p >= s->first && p < s->first + s->count)
            bsnd_voice_stop(d, (uint16_t)v);
    }

    if (s->image) d->release(s->image);
    memset(s, 0, sizeof(*s));

    // Ids are not compacted and patchCount is not lowered: a reload would then
    // reuse ids that a caller might still be holding. The gap simply stays,
    // which is what StartPatch/EndPatch let the original do too.
    return true;
}

// -- patches -----------------------------------------------------------------

static const BsndBankSlot* slot_for_patch(const BsndDriver* d, uint16_t id)
{
    int i;
    for (i = 0; i < BSND_MAX_BANKS; i++) {
        const BsndBankSlot* s = &d->bankSlot[i];
        if (s->used && id >= s->first && id < (uint16_t)(s->first + s->count))
            return s;
    }
    return NULL;
}

// Finds a patch in a loaded bank by name.
uint16_t bsnd_patch_id(const BsndDriver* d, const char* bank, const char* patch)
{
    // bSnd_GetPatchID, 0x0024d730: the bank by name, then the patch by name
    // inside it. 0xfffa for either miss, which is the value bSnd_VoicePlay
    // tests for before it turns it into its own 0xfffe.
    int i = bank ? slot_of(d, bank) : -1;
    uint32_t h;
    uint32_t k;
    const BsndBankSlot* s;

    if (i < 0 || !patch) return BSND_PATCH_NONE;
    s = &d->bankSlot[i];
    h = bchunk_hash(patch);
    for (k = 0; k < s->bank.count; k++) {
        SndPatch p;
        if (sndbank_get(&s->bank, k, &p) && p.hash == h)
            return (uint16_t)(s->first + k);
    }
    return BSND_PATCH_NONE;
}

bool bsnd_patch_get(const BsndDriver* d, uint16_t id, SndPatch* out)
{
    const BsndBankSlot* s = slot_for_patch(d, id);
    if (!s) return false;
    return sndbank_get(&s->bank, (uint32_t)(id - s->first), out);
}

unsigned bsnd_patch_channels(const BsndDriver* d, uint16_t id)
{
    // bSnd_GetPatchChannels, 0x0024baf8 -- GetChannelNum(LoopChannel) + 1 on
    // the disc, and the .SBK's own `channels` here, because audio_pack.py
    // joined the pair at build time. sndbank_check.py is what ties the two
    // together.
    SndPatch p;
    return bsnd_patch_get(d, id, &p) ? p.channels : 0;
}

// -- voices ------------------------------------------------------------------

// Starts one channel of a patch on one voice.
static void voice_start(BsndDriver* d, unsigned ch, const SndPatch* p,
                        unsigned chanIdx, uint32_t rate)
{
    const uint8_t* data;
    uint32_t bytes = 0;

    data = sndbank_channel(p, (int)chanIdx, &bytes);
    if (!data) return;
    d->key[ch] = BSND_KEY_ON;
    if (d->sink && d->sink->start)
        d->sink->start(d->sink->user, ch, data, bytes, p->samples,
                       p->coefs[chanIdx], rate, p->looping);
}

uint16_t bsnd_voice_play_pan(BsndDriver* d, const char* bank, const char* patch,
                             uint32_t rate, uint16_t volume, int8_t pan,
                             uint16_t voice)
{
    // 0x00247a28: a pan is turned into an azimuth and forgotten about. -128
    // stays -128, because GetAzimuthFromPan of it is 0x8000 -- behind -- and
    // 0x8000 comes back out of GetPanFromAzimuth as centre, which is the
    // patch's own pan on every record here anyway.
    return bsnd_voice_play(d, bank, patch, rate, volume,
                           bsnd_azimuth_from_pan(pan), voice);
}

uint16_t bsnd_voice_play(BsndDriver* d, const char* bank, const char* patch,
                         uint32_t rate, uint16_t volume, uint16_t azimuth,
                         uint16_t voice)
{
    return bsnd_voice_play_at(d, bank, patch, rate, volume, azimuth, 0, 0,
                              voice);
}

uint16_t bsnd_voice_play_part(BsndDriver* d, const char* bank,
                              const char* patch, uint32_t rate,
                              uint16_t volume, int8_t pan, uint32_t offset,
                              uint32_t size, uint16_t voice)
{
    return bsnd_voice_play_at(d, bank, patch, rate, volume,
                              bsnd_azimuth_from_pan(pan), offset, size, voice);
}

// bStrNCpy (0x002535a0): up to n bytes, stopping after the terminator, and
// none when n runs out first.
static void b_strncpy(char* dst, const char* src, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        dst[i] = src[i];
        if (src[i] == '\0') break;
    }
}

// The file a stream reads: the load path, then the name straight after it
// (0x002618d8 and 0x00262af4 copy one and append the other, 255 bytes in
// all). The port's buffer is always terminated.
static void stream_path(const BsndDriver* d, char* out, const char* name)
{
    size_t n = strlen(d->path);
    if (n > 255) n = 255;
    memcpy(out, d->path, n);
    b_strncpy(out + n, name, 255 - n);
    out[255] = '\0';
}

// The voice record a stream leaves, which bSnd_VoiceStop's Type 3 and the
// setters' StreamChannel test read. The ADSR is the default every voice
// starts from (0x0026129c, 0x00262d18). Not the bank and patch names,
// which the port does not keep.
static void stream_voice(BsndDriver* d, unsigned ch, uint32_t rate,
                         uint16_t volume, int8_t pan)
{
    BsndVoice* v = &d->voice[ch];
    v->pitch = rate;                // the rate asked for, unconverted
    v->volume = volume;
    v->pan = pan;
    v->adsr = 0x1a00000au;
    v->type = BSND_TYPE_STREAM;
    v->loopChannel = 0;
    v->streamChannel = BSND_MONO_STREAM;
    v->azimuth = bsnd_azimuth_from_pan(pan);
    v->patch = BSND_PATCH_NONE;
}

// Starts a sample streamed off the card on one voice.
static void stream_start(BsndDriver* d, unsigned ch,
                         const BsndStreamPart* parts, unsigned count,
                         uint32_t rate, uint16_t volume)
{
    // GetVolumesFromPan at pan 0, whatever the voice's pan (0x00261be8,
    // 0x00262cfc); then SOUND_StopStream on the slot and SOUND_PlayStream,
    // which keys the voice on (0x0026a920). The DSP gets the rate that
    // survives the SPU pitch register, as a patch does.
    uint16_t l, r;
    bsnd_volumes_from_pan(d, &l, &r, volume, 0);
    d->voice[ch].volL = l;
    d->voice[ch].volR = r;
    d->key[ch] = BSND_KEY_ON;
    d->streamVoice = (int16_t)ch;
    if (d->sink && d->sink->stream)
        d->sink->stream(d->sink->user, ch, parts, count,
                        bsnd_spu_to_hz(bsnd_hz_to_spu(rate)));
    if (d->sink && d->sink->mix) d->sink->mix(d->sink->user, ch, l, r);
}

// PlayChain, 0x00262848: the queue, the part that ends it already in, played
// on one voice as one stream. The first part's rate and volume are the
// stream's. A voice that cannot be had leaves the queue as it was.
static uint16_t play_chain(BsndDriver* d, uint16_t voice)
{
    BsndStreamPart parts[BSND_CHAIN_MAX];
    uint16_t rate = d->chain[0].rate, volume = d->chain[0].volume;
    unsigned i, n = d->chainCount;

    if (voice == BSND_VOICE_ALLOC) {
        int got = bsnd_find_free_channels(d, 0, d->voices - 1, 1);
        if (got < 0) return BSND_NO_PATCH;               // 0x00262a5c
        voice = (uint16_t)got;
    }
    // Retail writes whatever voice it is given; the port bounds it.
    if (voice >= d->voices) return BSND_BAD_VOICE;

    for (i = 0; i < n; i++) {
        const BsndChainPart* c = &d->chain[i];
        stream_path(d, parts[i].path, c->name);
        // Each part is a file opened past its VAG header (0x00262b98). The
        // first is moved to its part when it has an offset (0x00262d58);
        // the rest go to SOUND_ChainStreams with theirs, and one of 0 is
        // taken as the file's own start, as the first's is -- the IOP's
        // side of it is not on the disc, and the speech never asks.
        if (c->offset == 0) {
            parts[i].offset = BSND_VAG_HEADER;
            parts[i].size = 0;
        } else {
            parts[i].offset = c->offset;
            parts[i].size = c->size;
        }
    }
    stream_voice(d, voice, rate, volume, 0);
    stream_start(d, voice, parts, n, rate, volume);
    d->chainCount = 0;                                   // 0x00262f8c
    return voice;
}

// The master's "_STREAM" path, 0x0026129c.
static uint16_t stream_play(BsndDriver* d, const char* bank, const char* patch,
                            uint32_t rate, uint16_t volume, int8_t pan,
                            uint32_t offset, uint32_t size, uint16_t voice)
{
    BsndStreamPart part;
    char name[33];

    // 0x002612a8: with parts queued, this one is the last of them, and the
    // whole chain plays. Its rate goes in as it came, a u16.
    if (d->chainCount != 0) {
        BsndChainPart* c;
        // A full queue is one a chain left when it found no voice: retail
        // writes a ninth part past the queue, and PlayChain a ninth entry
        // past its frame. The port's last part takes the eighth's place.
        if (d->chainCount >= BSND_CHAIN_MAX)
            d->chainCount = BSND_CHAIN_MAX - 1;
        c = &d->chain[d->chainCount];
        b_strncpy(c->name, patch, 32);
        c->name[32] = '\0';
        c->offset = offset;
        c->rate = (uint16_t)rate;
        c->size = size;
        c->volume = volume;
        d->chainCount++;
        return play_chain(d, voice);
    }

    if (rate == BSND_RATE_PATCH) rate = 22050;           // 0x002612c8
    // bank[7] == 'S' is a stereo stream (0x0026131c), the jukebox's.
    if (bank[7] == 'S') return BSND_NO_PATCH;

    if (voice == BSND_VOICE_ALLOC) {
        int got = bsnd_find_free_channels(d, 0, d->voices - 1, 1);
        if (got < 0) return BSND_NO_PATCH;               // 0x002614dc
        voice = (uint16_t)got;
    }
    if (voice >= d->voices) return BSND_BAD_VOICE;       // the port's bound

    // The voice keeps its pan, and the azimuth back from it, though the
    // stream plays centred; EffectVolume is cleared (0x00261708).
    stream_voice(d, voice, rate, volume, pan);
    d->voice[voice].effectVolume = 0;

    // The file's name is the patch's first 32 bytes (0x00261304).
    b_strncpy(name, patch, 32);
    name[32] = '\0';
    stream_path(d, part.path, name);
    if (offset != 0) {                                   // 0x00261a28
        part.offset = offset;
        part.size = size;
    } else {
        part.offset = BSND_VAG_HEADER;
        part.size = 0;
    }
    stream_start(d, voice, &part, 1, rate, volume);
    return voice;
}

uint16_t bsnd_voice_play_at(BsndDriver* d, const char* bank, const char* patch,
                            uint32_t rate, uint16_t volume, uint16_t azimuth,
                            uint32_t offset, uint32_t size, uint16_t voice)
{
    // bSnd_VoicePlay, retail's 0x002611c0 and the demo's 0x00247f00.
    uint16_t id;
    SndPatch p;
    unsigned channels, n;
    uint32_t adsr;
    int8_t pan;

    // 0x00247fac, before anything else is looked at: where the sound is comes
    // in as an azimuth and becomes a pan straight away. -128 is not reachable
    // from any azimuth, which is what makes it usable as the "patch's own"
    // sentinel further down (0x00248f20).
    pan = bsnd_pan_from_azimuth(azimuth);

    if (bank && strncmp(bank, "_STREAM", 7) == 0)       // 0x0026128c
        return stream_play(d, bank, patch, rate, volume, pan, offset, size,
                           voice);
    if (bank && strncmp(bank, "_CHAIN", 16) == 0) {      // 0x00261e80
        // Queued, to play when a "_STREAM" part ends the chain. An eighth
        // part empties the queue instead (0x00261f74). On a full queue --
        // a chain that found no voice -- retail writes past it first.
        if (d->chainCount < BSND_CHAIN_MAX) {
            BsndChainPart* c = &d->chain[d->chainCount];
            b_strncpy(c->name, patch, 32);
            c->name[32] = '\0';
            c->offset = offset;
            c->size = size;
            c->rate = (uint16_t)rate;
            c->volume = volume;
        }
        if (++d->chainCount >= BSND_CHAIN_MAX) d->chainCount = 0;
        return voice;
    }

    // Anything else is a patch, which has no use for the part.
    id = bsnd_patch_id(d, bank, patch);
    if (id == BSND_PATCH_NONE) return BSND_NO_PATCH;   // 0x00248d2c
    if (!bsnd_patch_get(d, id, &p)) return BSND_NO_PATCH;
    channels = p.channels;

    if (voice == BSND_VOICE_ALLOC) {
        int got = bsnd_find_free_channels(d, 0, d->voices - 1, channels);
        if (got < 0) return BSND_NO_PATCH;             // 0x00248dec
        voice = (uint16_t)got;
    }
    // The original only bounds-checks this for stereo (0x00248e08), so a mono
    // patch played on voice 200 wrote 80 bytes past the voice table. The port
    // checks both. docs/formats/sound-driver.md records the divergence.
    if ((unsigned)voice + channels > d->voices) return BSND_BAD_VOICE;

    if (rate == BSND_RATE_PATCH) rate = p.rate;        // 0x00248e68
    if (volume == BSND_VOLUME_PATCH) volume = p.volume;
    // The rate the DSP is actually given is the one that survives the SPU
    // pitch register, so the port is out of tune by exactly as much as the
    // PS2 was and not by a different amount.
    rate = bsnd_spu_to_hz(bsnd_hz_to_spu(rate));

    // 0x00248fe8 reads the patch's own ADSR and falls back to this when it is
    // zero (0x00248ffc) -- and it is zero in all 469 records on the disc, so
    // this is what every one of them plays with. Attack 26, release 10, by
    // GetAttack/GetRelease at 0x0024d688/0x0024d6e0. audio_pack.py refuses to
    // build a bank whose records say otherwise, which is why .SBK does not
    // carry the field.
    adsr = 0x1a00000au;

    for (n = 0; n < channels; n++) {
        BsndVoice* v = &d->voice[voice + n];
        int8_t chanPan;
        uint16_t l, r;

        // A stereo patch is hard-panned, one voice a side (0x00248ef4); a mono
        // one takes the caller's pan, or the patch's when the caller passed
        // the -128 sentinel (0x00248f30).
        if (channels == 2) chanPan = (n == 0) ? -127 : 127;
        else chanPan = (pan == BSND_PAN_PATCH) ? BSND_PATCH_PAN : pan;

        bsnd_volumes_from_pan(d, &l, &r, volume, chanPan);
        // 0x00248f7c hands those two volumes to GetVolumesFromAzimuth when the
        // azimuth is non-zero -- but that function returns at its first
        // instruction unless the driver is in Prologic (0x0024f8d0), so in
        // stereo an azimuth reaches the mix only through the pan above. What
        // it does change is Type, which becomes 4 instead of the loop flag.

        v->pan = chanPan;
        // LoopChannel as the original rebuilds it: the loop bit, plus the
        // channel count in the high nibble (0x00249200). Everything that asks
        // a voice how wide it is reads this back through GetChannelNum.
        v->loopChannel = (uint8_t)((p.looping ? 1u : 0u)
                                   | ((unsigned)(channels - 1) << 4));
        v->streamChannel = -1;
        v->paused = 0;
        v->pitch = rate;
        v->volume = volume;
        v->effectVolume = p.effectVolume;
        v->azimuth = azimuth;
        v->type = azimuth ? 4u : (uint16_t)((p.looping ? 1u : 0u) + 1u);
        v->adsr = adsr;
        v->volL = l;
        v->volR = r;
        v->patch = id;

        voice_start(d, voice + n, &p, n, rate);
        if (d->sink && d->sink->mix) d->sink->mix(d->sink->user, voice + n, l, r);
    }
    return voice;
}

// How many channels a voice occupies, from its own LoopChannel -- the loop
// bound every setter below shares (GetChannelNum, 0x0024e660, plus one).
static unsigned voice_width(const BsndDriver* d, uint16_t voice)
{
    unsigned w;
    if (voice >= d->voices) return 0;
    w = (unsigned)(d->voice[voice].loopChannel >> 4) + 1u;
    if ((unsigned)voice + w > d->voices) w = d->voices - voice;
    return w;
}

// Stops a voice, every channel of it.
void bsnd_voice_stop(BsndDriver* d, uint16_t voice)
{
    // bSnd_VoiceStop, 0x00249e10, plus ClearVoice at 0x0024e4c8.
    unsigned w = voice_width(d, voice), n;
    for (n = 0; n < w; n++) {
        unsigned ch = voice + n;
        if (d->sink && d->sink->stop) d->sink->stop(d->sink->user, ch);
        if ((int)ch == d->streamVoice) d->streamVoice = -1;
        d->key[ch] = BSND_KEY_OFF;
        memset(&d->voice[ch], 0, sizeof(d->voice[ch]));
        d->voice[ch].streamChannel = -1;
        d->voice[ch].patch = BSND_PATCH_NONE;
    }
}

void bsnd_voice_pause(BsndDriver* d, uint16_t voice)
{
    unsigned w = voice_width(d, voice), n;          // bSnd_VoicePause, 0x00249c18
    for (n = 0; n < w; n++) {
        d->voice[voice + n].paused = 1;
        if (d->sink && d->sink->pause)
            d->sink->pause(d->sink->user, voice + n, true);
    }
}

void bsnd_voice_resume(BsndDriver* d, uint16_t voice)
{
    unsigned w = voice_width(d, voice), n;          // bSnd_VoiceResume, 0x00249d08
    for (n = 0; n < w; n++) {
        d->voice[voice + n].paused = 0;
        if (d->sink && d->sink->pause)
            d->sink->pause(d->sink->user, voice + n, false);
    }
}

bool bsnd_voice_paused(const BsndDriver* d, uint16_t voice)
{
    // bSnd_GetIsVoicePaused, 0x0024a210.
    return voice < d->voices && d->voice[voice].paused != 0;
}

bool bsnd_channel_busy(const BsndDriver* d, uint16_t voice)
{
    // bSnd_GetIsChannelBusy, 0x0024a0e8: the key status, not the voice table,
    // because a one-shot goes quiet without anyone telling the voice.
    return voice < d->voices && d->key[voice] != BSND_KEY_OFF;
}

// Sets a playing voice's volume, its pan kept.
void bsnd_set_voice_volume(BsndDriver* d, uint16_t voice, uint16_t volume)
{
    // bSnd_SetVoiceVolume, 0x0024a8d0. Prologic has its own path in the
    // original, which matrixes the volume into the IOP's surround encode.
    // The port has no encode (the mixer's Surround does that work), so
    // Prologic takes the stereo path: returning here, as a first cut did,
    // froze every engine, fade and slider at its starting volume.
    unsigned w = voice_width(d, voice), n;
    for (n = 0; n < w; n++) {
        BsndVoice* v = &d->voice[voice + n];
        uint16_t l, r;
        // The original skips a voice whose StreamChannel is not -1 (0x0024a94c):
        // a stream's volume is the IOP's business.
        if (v->streamChannel != -1) continue;
        bsnd_volumes_from_pan(d, &l, &r, volume, v->pan);
        v->volume = volume;
        v->volL = l;
        v->volR = r;
        if (d->sink && d->sink->mix) d->sink->mix(d->sink->user, voice + n, l, r);
    }
}

// Sets a playing voice's pan, its volume kept.
void bsnd_set_voice_pan(BsndDriver* d, uint16_t voice, int8_t pan)
{
    // bSnd_SetVoicePan, 0x0024a530.
    unsigned w = voice_width(d, voice), n;
    for (n = 0; n < w; n++) {
        BsndVoice* v = &d->voice[voice + n];
        uint16_t l, r;
        if (v->streamChannel != -1) continue;
        bsnd_volumes_from_pan(d, &l, &r, v->volume, pan);
        v->pan = pan;
        v->volL = l;
        v->volR = r;
        if (d->sink && d->sink->mix) d->sink->mix(d->sink->user, voice + n, l, r);
    }
}

// Sets a playing voice's volume and pan.
void bsnd_set_voice_volume_pan(BsndDriver* d, uint16_t voice, uint16_t volume,
                               int8_t pan)
{
    // bSnd_SetVoiceVolumePan, 0x0024ab40 -- one lookup instead of two, which
    // matters because setting them separately passes through an intermediate
    // mix the original never sends.
    unsigned w = voice_width(d, voice), n;
    for (n = 0; n < w; n++) {
        BsndVoice* v = &d->voice[voice + n];
        uint16_t l, r;
        if (v->streamChannel != -1) continue;
        bsnd_volumes_from_pan(d, &l, &r, volume, pan);
        v->volume = volume;
        v->pan = pan;
        v->volL = l;
        v->volR = r;
        if (d->sink && d->sink->mix) d->sink->mix(d->sink->user, voice + n, l, r);
    }
}

// Sets a playing voice's rate, rounded as the SPU's pitch is.
void bsnd_set_voice_pitch(BsndDriver* d, uint16_t voice, uint32_t hz)
{
    // bSnd_SetVoicePitch, 0x0024a410. The original converts once outside the
    // loop and stores the Hz, not the register value, so a later read gives
    // back what the caller asked for; the port stores what it will actually
    // play, because the round trip is the thing the checker is watching.
    unsigned w = voice_width(d, voice), n;
    uint32_t played = bsnd_spu_to_hz(bsnd_hz_to_spu(hz));
    for (n = 0; n < w; n++) {
        d->voice[voice + n].pitch = played;
        if (d->sink && d->sink->rate)
            d->sink->rate(d->sink->user, voice + n, played);
    }
}

uint16_t bsnd_get_voice_volume(const BsndDriver* d, uint16_t voice)
{
    return voice < d->voices ? d->voice[voice].volume : 0;   // 0x0024afd8
}

int8_t bsnd_get_voice_pan(const BsndDriver* d, uint16_t voice)
{
    return voice < d->voices ? d->voice[voice].pan : 0;      // 0x0024b100
}

uint32_t bsnd_get_voice_pitch(const BsndDriver* d, uint16_t voice)
{
    return voice < d->voices ? d->voice[voice].pitch : 0;    // 0x0024af78
}

uint16_t bsnd_lock_channels(BsndDriver* d, uint16_t count)
{
    // bSnd_LockChannels, 0x002638a0: SOUND_FindFreeSPUChannels(47, 0, count,
    // false, lockTable), from the top down, then a lock byte per channel.
    int first = bsnd_find_free_channels(d, d->voices - 1, 0, count);
    unsigned n;
    if (first < 0) return BSND_BAD_VOICE;
    for (n = 0; n < count; n++) d->lock[first + n] = 1;
    return (uint16_t)first;
}

void bsnd_unlock_channels(BsndDriver* d, uint16_t first, uint16_t count)
{
    unsigned n;                                  // bSnd_UnlockChannels, 0x002639a0
    for (n = 0; n < count && first + n < d->voices; n++) d->lock[first + n] = 0;
}

void bsnd_set_voice_azimuth(BsndDriver* d, uint16_t voice, uint16_t azimuth)
{
    // 0x00263f40 tests the first channel's StreamChannel, then hands each
    // channel to 0x00263ce0: the pan of the azimuth, the volumes of that pan
    // at the channel's own volume, each masked to 15 bits, and the pan, the
    // azimuth and both volumes kept. GetVolumesFromAzimuth comes between in
    // any mode but mono and returns at once unless the mode is Prologic.
    unsigned w = voice_width(d, voice), n;
    if (w == 0 || d->voice[voice].streamChannel != -1) return;
    for (n = 0; n < w; n++) {
        BsndVoice* v = &d->voice[voice + n];
        int8_t pan = bsnd_pan_from_azimuth(azimuth);
        uint16_t l, r;
        bsnd_volumes_from_pan(d, &l, &r, v->volume, pan);
        l &= 0x7fff;
        r &= 0x7fff;
        v->pan = pan;
        v->azimuth = azimuth;
        v->volL = l;
        v->volR = r;
        if (d->sink && d->sink->mix) d->sink->mix(d->sink->user, voice + n, l, r);
    }
}

bool bsnd_stream_active(const BsndDriver* d, uint16_t voice)
{
    // 0x00263090 returns 0 at once for a StreamChannel below 0, and asks the
    // IOP's stream otherwise: SOUND_STREAM_INFO::Active, byte 18. There is
    // one mono stream, so a voice an older stream played on asks after the
    // newest, wherever it went.
    if (voice >= d->voices || d->voice[voice].streamChannel < 0) return false;
    if (d->streamVoice < 0) return false;
    return d->sink && d->sink->playing
        && d->sink->playing(d->sink->user, (unsigned)d->streamVoice);
}

uint16_t bsnd_bank_number(const BsndDriver* d, const char* name)
{
    int i = name ? slot_of(d, name) : -1;       // bSnd_BankNumber, 0x00260b38
    return i < 0 ? 0xffffu : (uint16_t)i;
}

unsigned bsnd_bank_patch_count(const BsndDriver* d, uint16_t bank)
{
    // bSnd_GetNumberOfPatches, 0x00264cf8.
    if (bank >= BSND_MAX_BANKS || !d->bankSlot[bank].used) return 0;
    return d->bankSlot[bank].count;
}

const char* bsnd_bank_patch_name(const BsndDriver* d, uint16_t bank, unsigned k)
{
    // bSnd_PatchName, 0x00264e10: bStrNCpy's 32 bytes into one static buffer.
    static char name[33];
    SndPatch p;
    if (bank >= BSND_MAX_BANKS || !d->bankSlot[bank].used) return NULL;
    if (k >= d->bankSlot[bank].count) return NULL;
    if (!sndbank_get(&d->bankSlot[bank].bank, k, &p)) return NULL;
    memcpy(name, p.name, sizeof(name));
    name[32] = 0;
    return name;
}

uint32_t bsnd_get_patch_pitch(const BsndDriver* d, const char* bank,
                              const char* patch)
{
    SndPatch p;                                 // bSnd_GetPatchPitch, 0x00264f58
    uint16_t id = bsnd_patch_id(d, bank, patch);
    if (id == BSND_PATCH_NONE || !bsnd_patch_get(d, id, &p)) return 0;
    return p.rate;
}

uint16_t bsnd_get_patch_volume(const BsndDriver* d, const char* bank,
                               const char* patch)
{
    SndPatch p;                                // bSnd_GetPatchVolume, 0x00265088
    uint16_t id = bsnd_patch_id(d, bank, patch);
    if (id == BSND_PATCH_NONE || !bsnd_patch_get(d, id, &p)) return 0;
    return p.volume;
}

unsigned bsnd_get_patch_channels(const BsndDriver* d, const char* bank,
                                 const char* patch)
{
    uint16_t id = bsnd_patch_id(d, bank, patch);  // 0x002652b0
    if (id == BSND_PATCH_NONE) return 0;
    return bsnd_patch_channels(d, id);
}

void bsnd_update(BsndDriver* d)
{
    // bSound::updateCompletedVoices, 0x0025bcf8. The SPU raised a bit in
    // SOUND_SPUKeyStatus when a voice ran out; ndsp has to be asked. Without
    // this the allocator would hand out 24 channels and then never another.
    unsigned i;
    if (!d->sink || !d->sink->playing) return;
    for (i = 0; i < d->voices; i++) {
        if (d->key[i] == BSND_KEY_OFF) continue;
        if (d->voice[i].paused) continue;
        if (d->sink->playing(d->sink->user, i)) continue;
        if (d->sink->stop) d->sink->stop(d->sink->user, i);
        if ((int)i == d->streamVoice) d->streamVoice = -1;
        d->key[i] = BSND_KEY_OFF;
        memset(&d->voice[i], 0, sizeof(d->voice[i]));
        d->voice[i].streamChannel = -1;
        d->voice[i].patch = BSND_PATCH_NONE;
    }
}

// -- the 3DS half ------------------------------------------------------------

#ifdef __3DS__
#include <3ds.h>

#include "bsndstream.h"
#include "gamedata.h"

// One ndsp channel per voice, and one waveBuf per channel because every patch
// is a single buffer: a one-shot plays it once, and a looping patch loops the
// whole thing, which is what audio_pack.py dropped the SPU lead-in to make
// possible (docs/formats/sound-bank.md).
static ndspWaveBuf gWave[BSND_MAX_VOICES];
static ndspAdpcmData gAdpcm[BSND_MAX_VOICES];
static bool gNdspReady;

static void hw_output_mode(uint8_t mode)
{
    if (!gNdspReady) return;
    ndspSetOutputMode(mode == BSND_MODE_MONO     ? NDSP_OUTPUT_MONO
                      : mode == BSND_MODE_PROLOGIC ? NDSP_OUTPUT_SURROUND
                      : NDSP_OUTPUT_STEREO);
}

// hw_mix's gain on every voice, 6 dB.
#define BSND_HW_GAIN 2.0f

// Starts an ADPCM sample on an ndsp channel.
static void hw_start(void* user, unsigned ch, const uint8_t* data,
                     uint32_t bytes, uint32_t samples, const int16_t* coefs,
                     uint32_t rate, bool looping)
{
    ndspWaveBuf* w = &gWave[ch];
    (void)user;
    if (ch >= BSND_MAX_VOICES) return;

    bsndstream_stop(ch);         // a patch on the stream's channel ends it
    ndspChnReset(ch);
    ndspChnSetInterp(ch, NDSP_INTERP_LINEAR);
    ndspChnSetRate(ch, (float)rate);
    ndspChnSetFormat(ch, NDSP_FORMAT_ADPCM);
    ndspChnSetAdpcmCoefs(ch, (u16*)coefs);

    // Every patch starts on a frame boundary with no history, because the
    // encoder was handed the whole patch as one block.
    memset(&gAdpcm[ch], 0, sizeof(gAdpcm[ch]));
    memset(w, 0, sizeof(*w));
    w->data_vaddr = data;
    w->nsamples = samples;
    w->adpcm_data = &gAdpcm[ch];
    w->looping = looping;
    // The bank's image was flushed whole when it was registered
    // (hw_registered), and only read since.
    (void)bytes;
    ndspChnWaveBufAdd(ch, w);
}

static void hw_stop(void* user, unsigned ch)
{
    (void)user;
    if (ch < BSND_MAX_VOICES) {
        bsndstream_stop(ch);
        ndspChnWaveBufClear(ch);
        gWave[ch].status = NDSP_WBUF_DONE;
    }
}

// Sets an ndsp channel's left and right volumes.
static void hw_mix(void* user, unsigned ch, uint16_t left, uint16_t right)
{
    float mix[12];
    (void)user;
    if (ch >= BSND_MAX_VOICES) return;
    memset(mix, 0, sizeof(mix));
    // The table's full scale is 16383, and volume comes in at up to 0x7fff,
    // so a patch recorded near full can land above 1.0. Clamping here rather
    // than scaling keeps quiet sounds at the relative level the disc set.
    // The port's gain on top: the disc's categories put the effects at
    // 0.31 to 0.55 of full for a TV's amplifier, too quiet on the 3DS's
    // speakers, so every voice plays 6 dB up. The music is its own channel
    // (jbstream.c) and keeps its level.
    mix[0] = left / 16383.0f;
    mix[1] = right / 16383.0f;
    if (mix[0] > 1.0f) mix[0] = 1.0f;
    if (mix[1] > 1.0f) mix[1] = 1.0f;
    mix[0] *= BSND_HW_GAIN;
    mix[1] *= BSND_HW_GAIN;
    ndspChnSetMix(ch, mix);
}

static void hw_rate(void* user, unsigned ch, uint32_t hz)
{
    (void)user;
    if (ch < BSND_MAX_VOICES) ndspChnSetRate(ch, (float)hz);
}

static void hw_pause(void* user, unsigned ch, bool paused)
{
    (void)user;
    if (ch < BSND_MAX_VOICES) ndspChnSetPaused(ch, paused);
}

static bool hw_playing(void* user, unsigned ch)
{
    (void)user;
    if (ch >= BSND_MAX_VOICES) return false;
    // A stream's waves come and go, and ndsp can run dry between two of
    // them while the worker reads; the stream knows when it has ended.
    if (bsndstream_owns(ch)) return bsndstream_playing(ch);
    return ndspChnIsPlaying(ch);
}

static void hw_stream(void* user, unsigned ch, const BsndStreamPart* parts,
                      unsigned count, uint32_t rate)
{
    (void)user;
    if (ch < BSND_MAX_VOICES) bsndstream_play(ch, parts, count, rate);
}

static const BsndSink kNdspSink = {
    hw_start, hw_stop, hw_mix, hw_rate, hw_pause, hw_playing, NULL, hw_stream
};

static void* hw_alloc(size_t n) { return linearAlloc(n); }
static void  hw_free(void* p)   { linearFree(p); }

// Once a bank is read in, it goes out of the CPU's cache for the DSP here, so
// that no start has to flush its patch: that is a DSP service call a sound.
static void hw_registered(const void* image, size_t size)
{
    if (gNdspReady) DSP_FlushDataCache(image, (u32)size);
}

bool bsnd_hw_init(BsndDriver* d)
{
    char path[GAMEDATA_MAX_PATH];

    bsnd_init(d, &kNdspSink, BSND_HW_VOICES);
    d->alloc = hw_alloc;
    d->release = hw_free;
    d->registered = hw_registered;

    if (R_FAILED(ndspInit())) {
        d->sink = NULL;          // silent, but every call above still works
        return false;
    }
    gNdspReady = true;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    // The speech's stream; without it the speech is silent and no more.
    bsndstream_init();

    if (gamedata_path("SOUND", path, sizeof(path)))
        bsnd_set_load_path(d, path);
    return true;
}

void bsnd_hw_close(BsndDriver* d)
{
    bsnd_close(d);
    bsndstream_exit();
    if (gNdspReady) {
        ndspExit();
        gNdspReady = false;
    }
}
#endif
