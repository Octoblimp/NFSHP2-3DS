// lockhash -- the world's checksum in parts: see lockhash.h.

#include "lockhash.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bmath.h"
#include "car.h"
#include "cardamage.h"
#include "cardriver.h"
#include "chopper.h"
#include "collisionbody.h"
#include "drivetrain.h"
#include "engine.h"
#include "mellowmover.h"
#include "physicscar.h"
#include "race.h"
#include "racecoord.h"
#include "realtime.h"
#include "smokeable.h"
#include "topology.h"
#include "track.h"
#include "world.h"

#define MASK      (NETSTEP_RING - 1)
#define DRAW_MASK (LOCKHASH_DRAWS - 1)

const char* const kLockHashParts[LOCKHASH_PARTS] = {
    "time", "seeds", "players", "racers", "cops", "traffic", "race",
};

const char* const kLockHashFields[LOCKHASH_FIELDS] = {
    "modes", "place", "motion", "body", "spin", "wheelmats", "wheels",
    "drive", "rel", "driver",
};

_Static_assert(LOCKHASH_CARS == WORLD_MAX_CARS, "a LockHash per slot");

typedef struct Draw {
    uint32_t frame;
    uint32_t at;
} Draw;

static struct {
    LockHashLogFn log;
    int           on;
    int           logged;     // the window's, once a race
    uint32_t      frame;      // the frame the draws are now
    LockHash      ring[NETSTEP_RING];
    uint32_t      ringFor[NETSTEP_RING];
    Draw          draws[LOCKHASH_DRAWS];
    uint32_t      drawn;      // every draw since GO
    uint32_t      differs;    // the frame lockhash_differs had
    uint32_t      viewSeed;   // bViewSeed's, from GO
} L;

// A line for the log, when there is one.
static void say(const char* fmt, ...)
{
    char    line[256];
    va_list ap;

    if (!L.log) return;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    L.log(line);
}

// ------------------------------------------------------------ the hash

static uint32_t mix(uint32_t h, uint32_t v)
{
    h ^= v;
    h *= 0x01000193u;
    return h ^ (h >> 15);
}

// `n` bytes, a multiple of 4, as words: every float as its bits.
static uint32_t mixBytes(uint32_t h, const void* p, size_t n)
{
    const uint8_t* b = p;
    size_t         i;

    for (i = 0; i + 4 <= n; i += 4) {
        uint32_t v;

        memcpy(&v, b + i, 4);
        h = mix(h, v);
    }
    return h;
}

#define SPAN(type, first, last) \
    (offsetof(type, last) + sizeof(((type*)0)->last) - offsetof(type, first))

// The engine sound's word, not the world's: a player's engine sound writes
// State.RedLineSyncRPM in its update (enginesound.c), which sound_update runs
// by the real clock, every 8 ms at most, and nothing else reads it. A console
// catching up runs the race's frames faster than that, so its players' cars
// held it from an older frame than the host's, and the players part differed
// while every car was where the host's was. It is in no part and no piece.
#define CAR_SOUND_RPM offsetof(CarState, RedLineSyncRPM)

// RelCoordMatrix is a cache: carstate_get_transform_matrix builds it from the
// car's velocity (or heading) when MatrixValid is 0 and sets it, and the
// car's mover clears it each step. While it is clear the matrix holds
// whatever its last build left, and no reader sees that. The car sound's
// car_world_to_car (carsound.c) builds it between the frames by the real
// clock, so a console catching up left a player's car an older frame's matrix
// than the host's, every car where the host's was. The matrix counts only
// while MatrixValid is set.
#define CAR_REL offsetof(CarState, RelCoordMatrix)

// The CarState's bytes from `from` to `to`, but the sound's word, and the
// relative matrix while it is not valid.
static uint32_t mixState(uint32_t h, const CarState* s, size_t from,
                         size_t to)
{
    const uint8_t* b = (const uint8_t*)s;

    if (from <= CAR_SOUND_RPM && CAR_SOUND_RPM < to) {
        h = mixBytes(h, b + from, CAR_SOUND_RPM - from);
        from = CAR_SOUND_RPM + sizeof(float);
    }
    if (!s->MatrixValid && from <= CAR_REL && CAR_REL < to) {
        h = mixBytes(h, b + from, CAR_REL - from);
        from = CAR_REL + sizeof(bMatrix4);
    }
    return mixBytes(h, b + from, to - from);
}

static uint32_t mixCar(uint32_t h, const Car* c)
{
    h = mix(h, (uint32_t)c->TheControlMode);
    h = mix(h, (uint32_t)c->TheMovementMode);
    return mixState(h, &c->State, offsetof(CarState, GeometryPosition),
                    offsetof(CarState, DistanceMoved) + sizeof(float));
}

// The CarState's pieces after the modes, each from its first field to the
// next piece's: together GeometryPosition to DistanceMoved, as mixCar,
// the sound's word left out of the drive and a stale matrix out of rel.
static const uint16_t kCarCuts[LOCKHASH_DRIVER] = {
    offsetof(CarState, GeometryPosition),
    offsetof(CarState, Velocity),
    offsetof(CarState, BodyMatrix),
    offsetof(CarState, AngularVelocity),
    offsetof(CarState, WheelMatrix),
    offsetof(CarState, WheelAngularVelocity),
    offsetof(CarState, Angle),
    offsetof(CarState, RelCoordMatrix),
    offsetof(CarState, DistanceMoved) + sizeof(float),
};

// The CarDriver's inputs, Steering to NitroFlag, and its DriveTarget's
// points and speeds as far as NumPoints, each point's x, y and z. A
// target is made on the stack and copied in, so what lies past NumPoints
// and in the fourth lanes is whatever the stack held.
static uint32_t driverHash(const CarDriver* d)
{
    uint32_t h = 0x811c9dc5u;
    int      i, n;

    if (d == NULL) return mix(h, 0);
    h = mix(h, (uint32_t)d->Steering);
    h = mixBytes(h, &d->Throttle, SPAN(CarDriver, Throttle, NitroFlag));
    n = d->MyDriveTarget.NumPoints;
    if (n < 0) n = 0;
    if (n > DRIVETARGET_MAX_POINTS) n = DRIVETARGET_MAX_POINTS;
    h = mix(h, (uint32_t)n);
    for (i = 0; i < n; i++) {
        h = mixBytes(h, &d->MyDriveTarget.Points[i], 3 * sizeof(float));
        h = mixBytes(h, &d->MyDriveTarget.CalculatedSpeed[i], sizeof(float));
    }
    return h;
}

// Hashes a car's state in parts, so that a difference can be placed.
static void carFields(const Car* c, uint32_t* f)
{
    int i;

    f[LOCKHASH_MODES] = mix(mix(0x811c9dc5u, (uint32_t)c->TheControlMode),
                            (uint32_t)c->TheMovementMode);
    for (i = 1; i < LOCKHASH_DRIVER; i++)
        f[i] = mixState(0x811c9dc5u, &c->State, kCarCuts[i - 1],
                        kCarCuts[i]);
    f[LOCKHASH_DRIVER] = driverHash(c->pCarDriver);
}

// A slot's pieces as one word, for the window's line of cars.
static uint32_t slotHash(const uint32_t* f)
{
    uint32_t h = 0x811c9dc5u;
    int      i;

    for (i = 0; i < LOCKHASH_FIELDS; i++) h = mix(h, f[i]);
    return h;
}

// The cars of the table from `first` to `last`, each with its slot.
static uint32_t mixCars(const World* w, int32_t first, int32_t last)
{
    uint32_t h = 0x811c9dc5u;
    int32_t  i;

    if (first < 0) first = 0;
    if (last > w->TotalNumCars) last = w->TotalNumCars;
    for (i = first; i < last; i++) {
        h = mix(h, (uint32_t)i);
        if (w->CarTable[i] != NULL) h = mixCar(h, w->CarTable[i]);
    }
    return h;
}

static uint32_t mixChopper(uint32_t h, const struct Chopper* c)
{
    if (c == NULL) return mix(h, 0);
    h = mix(h, 1);
    h = mixBytes(h, &c->TimeUntilThink, sizeof c->TimeUntilThink);
    h = mixBytes(h, &c->Plan, SPAN(struct Chopper, Plan, MoveMode));
    h = mixBytes(h, &c->TargetDistance, sizeof c->TargetDistance);
    return mixBytes(h, &c->BombRunType,
                    SPAN(struct Chopper, BombRunType, New960));
}

// Hashes the race and its coordinator.
static uint32_t mixRace(const Race* r, const RaceCoordinator* rc)
{
    uint32_t h = 0x811c9dc5u;
    int32_t  i, n;

    if (rc != NULL) {
        h = mix(h, (uint32_t)rc->CurrentRCState);
        h = mix(h, (uint32_t)rc->RCExecutingMessage);
        h = mix(h, (uint32_t)rc->DisplayingCountdownNumber);
        h = mix(h, (uint32_t)rc->BeforePauseRCState);
    }
    if (r == NULL) return mix(h, 0);
    h = mixBytes(h, r, SPAN(Race, RaceStage, DetectedOneCarRemaining));
    h = mix(h, (uint32_t)r->NumLapsInRace);
    h = mix(h, (uint32_t)r->ForceRaceFinishPosition);
    h = mix(h, (uint32_t)r->ForceRaceFinishPlayerNum);
    n = r->NumRacingCars;
    if (n < 0) n = 0;
    if (n > RACE_MAX_RACING_CARS) n = RACE_MAX_RACING_CARS;
    for (i = 0; i < n; i++)
        h = mixBytes(h, &r->RacingCarTable[i].CurrentBoundaryRegion,
                     SPAN(struct RacingCar, CurrentBoundaryRegion,
                          AverageSpeed));
    return h;
}

int LockHashDeep;

// A polygon by its place in the track's table: its slot and its address
// are each console's own.
static uint32_t polygonNumber(const TrackPolygon* tp)
{
    if (tp == NULL) return 0xffffffffu;
    return (uint32_t)(tp->pPolygon - TheTopologyTree.pPolygonTable);
}

// Hashes what the topology holds.
static uint32_t topoHash(const TopologyCoordinate* tc)
{
    uint32_t h = 0x811c9dc5u;
    int      i;

    h = mix(h, (uint32_t)tc->NumTrackPolygons);
    h = mix(h, (uint32_t)tc->TotalNumTrackPolygons);
    h = mixBytes(h, &tc->InterestBBoxMin, sizeof tc->InterestBBoxMin);
    h = mixBytes(h, &tc->CachedBBoxMin, sizeof tc->CachedBBoxMin);
    h = mixBytes(h, &tc->CachedBBoxMax, sizeof tc->CachedBBoxMax);
    h = mix(h, polygonNumber(tc->pLastTrackPolygon));
    for (i = 0; i < tc->TotalNumTrackPolygons; i++)
        h = mix(h, polygonNumber(tc->TrackPolygonTable[i]));
    return h;
}

// Hashes every collision body.
static uint32_t bodiesHash(void)
{
    uint32_t h = 0x811c9dc5u;
    int      i;

    if (pCollisionBodyTable == NULL) return 0;
    for (i = 0; i < pCollisionBodyNumberAllocator->MaxNumbers; i++) {
        const CollisionBody* b = pCollisionBodyTable[i];

        if (b == NULL) continue;
        h = mix(h, (uint32_t)i);
        h = mix(h, (uint32_t)b->Type);
    }
    return h;
}

// The hidden state of the racing cars, for finding what a part's difference
// came from: a byte for every 16 of each object, addresses left out, the
// last LOCKHASH_WINDOW frames of it. Only with LockHashDeep.
#define DEEP_CARS  4
#define DEEP_BYTES 1024
#define DEEP_OBJS  15
#define DEEP_WITS  48

typedef struct Deep {
    uint32_t frame;
    uint16_t at[DEEP_CARS][DEEP_OBJS + 1];
    uint8_t  b[DEEP_CARS][DEEP_BYTES];
    uint32_t glob[6];
    uint32_t raw[DEEP_CARS][72];
    int      wits;
    int16_t  id[DEEP_WITS][2];
    uint8_t  wit[DEEP_WITS][4];
} Deep;

static Deep*    s_deep;
static uint32_t s_ranFrame;   // the last frame kept, + 1

static bool isAddress(uint32_t v)
{
    return (v >= 0x00100000u && v < 0x00800000u)
        || (v >= 0x08000000u && v < 0x10000000u)
        || (v >= 0x14000000u && v < 0x1c000000u)
        || (v >= 0x30000000u && v < 0x3c000000u);
}

static uint8_t fold8(uint32_t h)
{
    h ^= h >> 16;
    return (uint8_t)(h ^ (h >> 8));
}

// Folds memory to a byte per four words, addresses left out.
static int deepBytes(uint8_t* out, int at, const void* p, size_t n)
{
    const uint32_t* v = (const uint32_t*)p;
    size_t          i, k, words = n / 4;

    if (p == NULL) return at;
    for (i = 0; i < words && at < DEEP_BYTES; i += 4) {
        uint32_t h = 0x811c9dc5u;

        for (k = i; k < i + 4 && k < words; k++)
            h = mix(h, isAddress(v[k]) ? 0 : v[k]);
        out[at++] = fold8(h);
    }
    return at;
}

// Notes one car's bodies in the deep record.
static void deepCar(Deep* d, int i, const Car* c)
{
    const CarCollisionBody* cb = c->pDynamicCollisionBody;
    const RigidBody*        rb = cb != NULL ? cb->Dynamic.pBody : NULL;
    const PhysicsCar*       pc = NULL;
    const MellowMover*      mm = NULL;
    uint16_t*               at = d->at[i];
    int                     k, n = 0, o = 0;

    if (rb != NULL && c->TheMovementMode == PHYSICS_MOVEMENT)
        pc = (const PhysicsCar*)c->pCarMover;
    if (rb != NULL && c->TheMovementMode == MELLOW_MOVEMENT)
        mm = (const MellowMover*)c->pCarMover;
    at[o++] = 0;
#define PUT(p, size) \
    at[o++] = (uint16_t)(n = deepBytes(d->b[i], n, (p), (size)))
    PUT(c, sizeof *c);
    PUT(cb, sizeof *cb);
    PUT(c->pCarDamage, sizeof *c->pCarDamage);
    PUT(rb, sizeof *rb);
    if (rb != NULL)
        memcpy(d->raw[i], rb,
               sizeof *rb < sizeof d->raw[i] ? sizeof *rb : sizeof d->raw[i]);
    PUT(pc ? (const void*)pc : (const void*)mm, pc ? sizeof *pc : sizeof *mm);
    for (k = 0; k < 4; k++)
        PUT(pc ? pc->pWheel[k] : mm ? mm->pWheels[k] : NULL,
            sizeof(Wheel));
    PUT(pc ? pc->pEngine : NULL, sizeof *pc->pEngine);
    PUT(pc ? pc->pDriveTrain : NULL, sizeof *pc->pDriveTrain);
    PUT(pc ? pc->pAerodynamics : mm ? mm->pAerodynamics : NULL,
        sizeof(Aerodynamics));
    PUT(mm ? mm->pMellovator : NULL, sizeof *mm->pMellovator);
    PUT(c->MyDriver, sizeof *c->MyDriver);
    PUT(&c->TheTopologyCoordinate, sizeof c->TheTopologyCoordinate);
#undef PUT
}

// Fills a frame's deep record: the globals, the cars and the witnesses.
static void deepFill(Deep* d, uint32_t n, World* w)
{
    const CollisionBodyWitness* wit;
    int                         i;

    memset(d, 0, sizeof *d);
    d->frame = n;
    d->glob[0] = (uint32_t)WorldTimer;
    d->glob[1] = bDefaultSeed;
    d->glob[2] = mixBytes(0x811c9dc5u, w, sizeof(int32_t) * 4);
    d->glob[3] = (uint32_t)pCollisionBodyNumberAllocator->LowestFreeNumber;
    d->glob[4] = (uint32_t)AwakeSmokeablesCount;
#ifdef __arm__
    __asm__ volatile("vmrs %0, fpscr" : "=r"(d->glob[5]));
    d->glob[5] &= 0x03c00000u;   // the rounding and the flushing
#endif
    for (i = 0; i < DEEP_CARS && i < w->TotalNumCars; i++)
        if (w->CarTable[i] != NULL) deepCar(d, i, w->CarTable[i]);
    for (wit = CollisionBodyWitnessList.next;
         wit != NULL
         && (const void*)wit != (const void*)&CollisionBodyWitnessList
         && d->wits < DEEP_WITS;
         wit = wit->Link.next) {
        const VCWitness* v = &wit->Witness;

        i = d->wits++;
        d->id[i][0]  = wit->pBody1->ID;
        d->id[i][1]  = wit->pBody2->ID;
        d->wit[i][0] = (uint8_t)v->SwitchState;
        d->wit[i][1] = fold8((uint32_t)((const char*)v->F1
                                        - (const char*)v->P1));
        d->wit[i][2] = fold8((uint32_t)((const char*)v->F2
                                        - (const char*)v->P2));
        d->wit[i][3] = fold8(mixBytes(0x811c9dc5u, &v->Distance,
                                      sizeof v->Distance));
    }
}

static const char* const kDeepName[DEEP_OBJS] = {
    "car", "body", "damage", "rigid", "mover", "wheel0", "wheel1", "wheel2",
    "wheel3", "engine", "train", "aero", "mellovator", "driver", "topology",
};

static void deepFrame(uint32_t n, World* w)
{
    if (s_deep == NULL)
        s_deep = (Deep*)calloc(2 * LOCKHASH_WINDOW, sizeof *s_deep);
    if (s_deep == NULL || w == NULL) return;
    deepFill(&s_deep[n % LOCKHASH_WINDOW], n, w);
    s_ranFrame = n + 1;
}

// The world as the step about to run finds it, beside the one it leaves:
// a difference already here came from outside the simulation.
void lockhash_begins(World* w)
{
    uint32_t n = s_ranFrame;

    if (!L.on || !LockHashDeep || s_deep == NULL || w == NULL || n == 0)
        return;
    s_ranFrame = 0;
    deepFill(&s_deep[LOCKHASH_WINDOW + n % LOCKHASH_WINDOW], n, w);
}

// Logs a frame's deep record.
static void deepLog(uint32_t n, int begins)
{
    const char* tag = begins ? "pre" : "deep";
    const Deep* d;
    char        line[256];
    int         i, o, k;

    if (s_deep == NULL) return;
    d = &s_deep[(begins ? LOCKHASH_WINDOW : 0) + n % LOCKHASH_WINDOW];
    if (d->frame != n) return;
    say("%s %lu globals %08lx %08lx %08lx %08lx %08lx %08lx", tag,
        (unsigned long)n, (unsigned long)d->glob[0],
        (unsigned long)d->glob[1], (unsigned long)d->glob[2],
        (unsigned long)d->glob[3], (unsigned long)d->glob[4],
        (unsigned long)d->glob[5]);
    for (i = 0; i < DEEP_CARS; i++)
        for (o = 0; o < DEEP_OBJS; o++)
            for (k = d->at[i][o]; k < d->at[i][o + 1];) {
                int len = snprintf(line, sizeof line, "%s %lu %d %s %d ",
                                   tag, (unsigned long)n, i, kDeepName[o],
                                   (k - d->at[i][o]) * 16);
                int e;

                for (e = 0; e < 96 && k < d->at[i][o + 1]; e++, k++)
                    len += snprintf(line + len, sizeof line - (size_t)len,
                                    "%02x", d->b[i][k]);
                say("%s", line);
            }
    if (n == L.differs)
        for (i = 0; i < DEEP_CARS; i++)
            for (k = 0; k < 72; k += 8)
                say("%s %lu raw %d %d %08lx %08lx %08lx %08lx %08lx %08lx "
                    "%08lx %08lx", tag, (unsigned long)n, i, k * 4,
                    (unsigned long)d->raw[i][k],
                    (unsigned long)d->raw[i][k + 1],
                    (unsigned long)d->raw[i][k + 2],
                    (unsigned long)d->raw[i][k + 3],
                    (unsigned long)d->raw[i][k + 4],
                    (unsigned long)d->raw[i][k + 5],
                    (unsigned long)d->raw[i][k + 6],
                    (unsigned long)d->raw[i][k + 7]);
    for (i = 0; i < d->wits; i++)
        say("%s %lu wit %d %d %02x%02x%02x%02x", tag, (unsigned long)n,
            d->id[i][0], d->id[i][1], d->wit[i][0], d->wit[i][1],
            d->wit[i][2], d->wit[i][3]);
}

void lockhash_world(World* w, LockHash* h)
{
    uint32_t t;
    int32_t  i;

    memset(h, 0, sizeof *h);
    if (w == NULL) return;
    t = mix(0x811c9dc5u, (uint32_t)WorldTimer);
    t = mixBytes(t, &w->fTimeToRemainPaused,
                 SPAN(World, fTimeToRemainPaused, fTimeScaleTimer));
    t = mix(t, (uint32_t)w->TimeScaleCallbackParam);
    h->part[LOCKHASH_TIME] = mix(t, world_calculate_debug_checksum(w));
    h->part[LOCKHASH_SEEDS] =
        mix(mix(0x811c9dc5u, bDefaultSeed), w->WorldRandomSeed);
    h->part[LOCKHASH_PLAYERS] = mixCars(w, 0, w->AICarPos);
    h->part[LOCKHASH_RACERS]  = mixCars(w, w->AICarPos, w->CopCarPos);
    h->part[LOCKHASH_COPS]    = mixChopper(
        mixCars(w, w->CopCarPos, w->TrafficCarPos), w->Helicopter);
    h->part[LOCKHASH_TRAFFIC] =
        mixCars(w, w->TrafficCarPos, w->TotalNumCars);
    h->part[LOCKHASH_RACE] = mixRace(pCurrentRace, pRaceCoordinator);

    h->clock[0] = (uint32_t)WorldTimer;
    h->clock[1] = (uint32_t)WorldLoopCounter;
    for (i = 0; i < LOCKHASH_CARS && i < w->TotalNumCars; i++)
        if (w->CarTable[i] != NULL) carFields(w->CarTable[i], h->car[i]);
    if (!LockHashDeep) return;
    for (i = 0; i < LOCKHASH_CARS && i < w->TotalNumCars; i++)
        if (w->CarTable[i] != NULL)
            h->topo[i] = topoHash(&w->CarTable[i]->TheTopologyCoordinate);
    h->bodies = bodiesHash();
}

uint16_t lockhash_fold(const LockHash* h)
{
    uint32_t s = 0;
    int      i;

    for (i = 0; i < LOCKHASH_PARTS; i++) s = s * 33u + h->part[i];
    return (uint16_t)((s >> 16) + s);
}

// ------------------------------------------------------------ the draws

static void watch(void* at)
{
    Draw* d = &L.draws[L.drawn & DRAW_MASK];

    d->frame = L.frame;
    d->at    = (uint32_t)(uintptr_t)at;
    L.drawn++;
}

// ------------------------------------------------------------ the race's

void lockhash_start(LockHashLogFn log)
{
    int i;

    memset(&L, 0, sizeof L);
    L.log = log;
    L.on  = 1;
    for (i = 0; i < NETSTEP_RING; i++) L.ringFor[i] = NETSTEP_NONE;
    bDefaultSeedWatch = watch;
    L.viewSeed = bDefaultSeed ^ 0x5bd1e995u;
    bViewSeed  = &L.viewSeed;
}

void lockhash_stop(void)
{
    if (!L.on) return;
    L.on = 0;
    if (bDefaultSeedWatch == watch) bDefaultSeedWatch = NULL;
    if (bViewSeed == &L.viewSeed) bViewSeed = &bDefaultSeed;
}

// Logs a frame's hash, part by part.
static void logParts(const char* what, uint32_t n, const LockHash* h)
{
    say("lockhash: %s %lu time %08lx seeds %08lx players %08lx racers %08lx "
        "cops %08lx traffic %08lx race %08lx",
        what, (unsigned long)n,
        (unsigned long)h->part[LOCKHASH_TIME],
        (unsigned long)h->part[LOCKHASH_SEEDS],
        (unsigned long)h->part[LOCKHASH_PLAYERS],
        (unsigned long)h->part[LOCKHASH_RACERS],
        (unsigned long)h->part[LOCKHASH_COPS],
        (unsigned long)h->part[LOCKHASH_TRAFFIC],
        (unsigned long)h->part[LOCKHASH_RACE]);
}

uint16_t lockhash_ran(uint32_t n, World* w)
{
    LockHash* h = &L.ring[n & MASK];

    lockhash_world(w, h);
    if (LockHashDeep) deepFrame(n, w);
    L.ringFor[n & MASK] = n;
    L.frame = n + 1;
    if (n % NETSTEP_LOG_EVERY == 0) logParts("frame", n, h);
    return lockhash_fold(h);
}

// Frame `n`'s draws, LOCKHASH_LINE to a line, from those still kept.
static void logDraws(uint32_t n)
{
    char     line[256];
    size_t   len = 0;
    uint32_t i, first, count = 0, onLine = 0;

    first = L.drawn > LOCKHASH_DRAWS ? L.drawn - LOCKHASH_DRAWS : 0;
    for (i = first; i < L.drawn; i++)
        if (L.draws[i & DRAW_MASK].frame == n) count++;
    say("lockhash: draws %lu: %lu", (unsigned long)n, (unsigned long)count);
    for (i = first; i < L.drawn; i++) {
        const Draw* d = &L.draws[i & DRAW_MASK];

        if (d->frame != n) continue;
        if (onLine == 0)
            len = (size_t)snprintf(line, sizeof line, "lockhash: at %lu:",
                                   (unsigned long)n);
        len += (size_t)snprintf(line + len, sizeof line - len, " %08lx",
                                (unsigned long)d->at);
        if (++onLine == LOCKHASH_LINE) {
            say("%s", line);
            onLine = 0;
        }
    }
    if (onLine) say("%s", line);
}

// Frame n's clocks and a word for each slot, LOCKHASH_CARS of them.
static void logCars(uint32_t n, const LockHash* h)
{
    char   line[256];
    size_t len;
    int    i;

    len = (size_t)snprintf(line, sizeof line,
                           "lockhash: cars %lu timer %08lx loop %08lx:",
                           (unsigned long)n, (unsigned long)h->clock[0],
                           (unsigned long)h->clock[1]);
    for (i = 0; i < LOCKHASH_CARS; i++)
        len += (size_t)snprintf(line + len, sizeof line - len, " %08lx",
                                (unsigned long)slotHash(h->car[i]));
    say("%s", line);
}

// Frame n's topologies, a word for each slot, and its bodies (LockHashDeep).
static void logDeep(uint32_t n, const LockHash* h)
{
    char   line[256];
    size_t len;
    int    i;

    len = (size_t)snprintf(line, sizeof line,
                           "lockhash: topo %lu bodies %08lx:",
                           (unsigned long)n, (unsigned long)h->bodies);
    for (i = 0; i < LOCKHASH_CARS; i++)
        len += (size_t)snprintf(line + len, sizeof line - len, " %08lx",
                                (unsigned long)h->topo[i]);
    say("%s", line);
}

// Frame n's cars in pieces, a line for each slot that has one.
static void logFields(uint32_t n, const LockHash* h)
{
    char   line[256];
    size_t len;
    int    i, k;

    for (i = 0; i < LOCKHASH_CARS; i++) {
        uint32_t any = 0;

        for (k = 0; k < LOCKHASH_FIELDS; k++) any |= h->car[i][k];
        if (any == 0) continue;
        len = (size_t)snprintf(line, sizeof line, "lockhash: fields %lu %d:",
                               (unsigned long)n, i);
        for (k = 0; k < LOCKHASH_FIELDS; k++)
            len += (size_t)snprintf(line + len, sizeof line - len, " %08lx",
                                    (unsigned long)h->car[i][k]);
        say("%s", line);
    }
}

void lockhash_differs(uint32_t n)
{
    uint32_t k;

    if (!L.on || L.logged) return;
    L.logged = 1;
    L.differs = n;
    say("lockhash: frame %lu differs; the %d frames up to it", (unsigned long)n,
        LOCKHASH_WINDOW);
    for (k = 0; k < LOCKHASH_WINDOW; k++) {
        uint32_t f = n - (LOCKHASH_WINDOW - 1) + k;

        if (n < LOCKHASH_WINDOW - 1 - k) continue;   // before frame 0
        if (L.ringFor[f & MASK] != f) continue;
        logParts("parts", f, &L.ring[f & MASK]);
        logDraws(f);
        logCars(f, &L.ring[f & MASK]);
        if (LockHashDeep) {
            logDeep(f, &L.ring[f & MASK]);
            deepLog(f, 1);
            deepLog(f, 0);
        }
    }
    if (L.ringFor[n & MASK] == n) logFields(n, &L.ring[n & MASK]);
}
