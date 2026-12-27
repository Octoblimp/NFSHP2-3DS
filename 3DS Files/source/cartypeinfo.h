// cartypeinfo -- CarTypeInfo (0x0017ff38 .. 0x00180500) and the Info
// structs nested inside it.
//
// CarTypeInfo is the car type's data record: 1376 bytes of tuning and
// presentation loaded from the car data, one per car in the game, shared by
// every instance of that car. Nothing here simulates anything. What the rest
// of the car code needs from it is the *layout* -- Wheel, Suspension, Engine,
// DriveTrain, the tyre model and Car all index into it -- so this header is
// mostly a map, and the seven functions are a thin edge.
//
// The prefix CarState already uses (CenterOfGravity at 272, Wheels at 288)
// is re-declared here in full and agrees with carstate.h to the byte.
//
// One field is NOT in the .mdebug dump: a pointer at byte 1368, between
// DefaultSkinNumber and Pad1, which the six string accessors dereference.
// It points at a CarSpecs record of translated-string ids. The dump omits
// it because it is a private member the STABS entry for CarTypeInfo does
// not carry; it was recovered from `lw v0,1368(a0)` in all six. InitCarInfo
// (carinfo.h) fills it in at boot.
//
// The nested Info structs split three ways. The ones the physics reads are
// spelled out (WheelInfo, TireInfo, SuspensionInfo, DriveTrainInfo,
// RigidBodyInfo, AeroInfo, ControlInfo; EngineInfo lives in engine.h). The
// ones belonging to later tasks -- sound, camera, HUD -- are carried as
// sized opaque blocks so the offsets after them stay right. Nothing is
// guessed: every block's size comes from the dump.
//
// Retail packs four bytes at 228, where the demo's .mdebug has three
// words (HighPerformance 228, NumAvailableSkins 232, CarClass 236):
// HighPerformance, NumAvailableSkins, CarClass and a fourth, set on the
// open-topped cars (CARRERAGT, BMWZ8, SPIDER, VAUXHALL and their HP
// twins), then eight bytes that are 0 in every record. Retail reads each
// with lb: PhysicsCar 228, GetRandomSkin 229, RealDriver::Drive 230,
// CarRenderInfo::Render 231. OpenTop is the port's name.
//
// See docs/formats/car-type-info.md.

#ifndef CARTYPEINFO_H
#define CARTYPEINFO_H

#include <stddef.h>
#include <stdint.h>

#include "bvector.h"
#include "bmatrix.h"
#include "camerainfo.h"
#include "engine.h"
#include "langtab.h"
#include "rigidbody.h"

// -------------------------------------------------------- nested records

// 32 bytes. Position is three bare floats, not a bVector3 -- there is no
// pad, which is why Radius lands at 12. carstate.h says the same.
//
// OffsetY is the demo's first Padding word. Retail's
// CarState::CalculateWheelMatrices (0x001c0d78) adds it to both wheel
// matrices' y, and GLOBALB fills it: signed against PositionY, it pulls
// each wheel of the first 49 records 1 to 7 cm in, and is 0 in the last
// 15. The demo's code never reads it. OffsetY is the port's name.
typedef struct WheelInfo {
    float   PositionX;   //  0
    float   PositionY;   //  4
    float   PositionZ;   //  8
    float   Radius;      // 12
    float   Width;       // 16
    int32_t WheelNumber; // 20
    float   OffsetY;     // 24
    float   Padding;     // 28
} WheelInfo;

// 32 bytes. Two of these in CarTypeInfo -- front and rear.
typedef struct TireInfo {
    float MaxSlipAngle;               //  0
    float MaxLoad;                    //  4
    float ForceScale;                 //  8
    float StaticFrictionCoefficient;  // 12
    float DynamicFrictionCoefficient; // 16
    float dummy[3];                   // 20
} TireInfo;

// 32 bytes. Two of these -- front and rear. Damping and BumpStop are
// two-element arrays; Suspension::GetDamping picks [1] when the
// suspension velocity is <= 0 and [0] when it is positive.
typedef struct SuspensionInfo {
    float Progression;             //  0
    float Stiffness;               //  4
    float Damping[2];              //  8
    float SwayBarStiffness;        // 16
    float BumpStop[2];             // 20
    float MaxRenderingCompression; // 28
} SuspensionInfo;

// 64 bytes.
typedef struct DriveTrainInfo {
    float   ShiftUpPoint;    //  0
    float   ShiftDownRPM;    //  4
    float   FinalDrive[2];   //  8
    float   TorqueSplit;     // 16
    float   ClutchStiffness; // 20
    int32_t NumGears;        // 24
    float   ShiftSpeed;      // 28
    float   GearRatios[8];   // 32
} DriveTrainInfo;

// 80 bytes, and it is rigidbody.h's -- CarTypeInfo calls its copy `Body`.
// It was written out in both headers until Suspension became the first
// translation unit to include the pair, at which point the two identical
// definitions became a redefinition error rather than a duplication
// nobody had to notice.

// 16 bytes.
typedef struct AeroInfo {
    float Drag;                 //  0
    float FrontDownforce;       //  4
    float RearDownforce;        //  8
    float AutoBalanceDownforce; // 12
} AeroInfo;

// 48 bytes.
typedef struct ControlInfo {
    float Steering;             //  0
    float Brake;                //  4
    float EBrake;               //  8
    float BrakeBias;            // 12
    float YawControl;           // 16
    float YawControlNFS;        // 20
    float MaxZMomentAcc;        // 24
    float MaxZMomentAccExtreme; // 28
    float SpeedLimiter;         // 32
    float dummy[3];             // 36
} ControlInfo;

// SoundInfo, 144 bytes, as the stabs give it (`SoundInfo:Tt1030=s144`).
// BaseName is the car's own sound region, which sound::LoadRegionsInGame
// loads; the player's horn is that region's sample named Prefix + "Horn"
// (BasePlayerCarSound::GetHornSample, carsound.h). The engine's fields are
// step 14-4's.
typedef struct SoundInfo {
    char    BaseName[32];       //   0
    float   HornPitch;          //  32
    int16_t AIEngineNumber;     //  36
    char    Prefix[8];          //  38
    int16_t IdleOffset;         //  46
    char    Timbre[4];          //  48
    int16_t BendRange;          //  52
    int16_t BaseAdd;            //  54
    int16_t Detune[12];         //  56
    float   Volume[12];         //  80
    int16_t RedLineOffset;      // 128
    int16_t TopGearOffset;      // 130
    uint8_t pad[12];            // 132
} SoundInfo;                    // 144

// The record at CarTypeInfo+1368: a row of retail's CarLanguageInfo table
// (0x0030d578, carinfo.h), 28 bytes. The car type it is for, then six
// translated-string ids. Retail has one more word than the demo's 24: the
// top speed in km/h went in after the one in mph, so BHP and the two
// names each sit a word later. The names come from what the ids translate
// to (the Corvette's: "3.9", "171", "275", "405", "Chevrolet Corvette
// Z06", "Corvette").
typedef struct CarSpecs {
    int32_t CarType;     //  0, FindCarLanguageInfo's key
    int32_t ZeroTo60;    //  4
    int32_t TopSpeedMph; //  8
    int32_t TopSpeedKph; // 12
    int32_t BHP;         // 16
    int32_t FullName;    // 20
    int32_t ShortName;   // 24
} CarSpecs;

// ------------------------------------------------------------ the record

typedef struct CarTypeInfo {
    char            CarTypeName[32];                     //    0
    char            BaseModelName[32];                   //   32
    char            GeometryFilename[32];                //   64
    char            CompressedGeometryFilename[32];      //   96
    char            DashGeometryFilename[32];            //  128
    char            CompressedDashGeometryFilename[32];  //  160
    char            ManufacturerName[16];                //  192
    bVector3        HeadlightPosition;                   //  208
    float           HeadlightFOV;                        //  224
    int8_t          HighPerformance;                     //  228  lb
    int8_t          NumAvailableSkins;                   //  229  lb
    int8_t          CarClass;                            //  230  lb
    int8_t          OpenTop;                             //  231  lb
    int32_t         Pad232[2];                           //  232  0 on the disc
    bVector3        DriverRenderingOffset;               //  240
    bVector3        InCarSteeringWheelRenderingOffset;   //  256
    bVector3        CenterOfGravity;                     //  272
    WheelInfo       Wheels[4];                           //  288
    TireInfo        Tires[2];                            //  416
    RigidBodyInfo   Body;                                //  480
    SuspensionInfo  Suspension[2];                       //  560
    DriveTrainInfo  DriveTrain;                          //  624
    EngineInfo      Engine;                              //  688
    AeroInfo        Aero;                                //  752
    ControlInfo     Control;                             //  768
    SoundInfo       Sound;                               //  816
    CameraInfo      Camera;                              //  960
    uint8_t         HudInfo[80];                         // 1232
    uint8_t         LocationProb[20];                    // 1312
    int32_t         Type;                                // 1332
    int32_t         UsageType;                           // 1336
    int32_t         InitialLockStatus;                   // 1340
    int32_t         BeACopLockStatus;                    // 1344
    int8_t          AvailableSkins[10];                  // 1348
    uint8_t         Dummy[6];                            // 1358
    int32_t         DefaultSkinNumber;                   // 1364
    const CarSpecs *pCarSpecs;                           // 1368
    int32_t         Pad1;                                // 1372
} CarTypeInfo;

// 12CarUsageType, UsageType's values, named as the stabs name them. Car's
// constructor picks the sound by them and gives a traffic car no CarDamage.
#define CAR_USAGE_TYPE_RACING  0
#define CAR_USAGE_TYPE_COP     1
#define CAR_USAGE_TYPE_TRAFFIC 2

// One pointer, and it is the last field but one, so the widening is a
// single term -- unlike Engine, this one does fit the CARSTATE_SLACK
// shape. pCarSpecs also forces the whole struct to 8-byte alignment on a
// 64-bit host, so the tail pads out; sizeof is checked with that in mind.
#define CARTYPEINFO_SLACK ((size_t)(sizeof(void *) - 4))

#ifndef CARTYPEINFO_NO_ASSERT
typedef char cartypeinfo_layout_check[
    (offsetof(CarTypeInfo, ManufacturerName)  ==  192
     && offsetof(CarTypeInfo, HeadlightPosition)  == 208
     && offsetof(CarTypeInfo, HeadlightFOV)       == 224
     && offsetof(CarTypeInfo, HighPerformance)    == 228
     && offsetof(CarTypeInfo, NumAvailableSkins)  == 229
     && offsetof(CarTypeInfo, CarClass)           == 230
     && offsetof(CarTypeInfo, OpenTop)            == 231
     && offsetof(CarTypeInfo, DriverRenderingOffset) == 240
     && offsetof(CarTypeInfo, CenterOfGravity)    == 272
     && offsetof(CarTypeInfo, Wheels)             == 288
     && offsetof(CarTypeInfo, Tires)              == 416
     && offsetof(CarTypeInfo, Body)               == 480
     && offsetof(CarTypeInfo, Suspension)         == 560
     && offsetof(CarTypeInfo, DriveTrain)         == 624
     && offsetof(CarTypeInfo, Engine)             == 688
     && offsetof(CarTypeInfo, Aero)               == 752
     && offsetof(CarTypeInfo, Control)            == 768
     && offsetof(CarTypeInfo, Sound)              == 816
     && offsetof(CarTypeInfo, Camera)             == 960
     && offsetof(CarTypeInfo, HudInfo)            == 1232
     && offsetof(CarTypeInfo, LocationProb)       == 1312
     && offsetof(CarTypeInfo, Type)               == 1332
     && offsetof(CarTypeInfo, AvailableSkins)     == 1348
     && offsetof(CarTypeInfo, DefaultSkinNumber)  == 1364
     && offsetof(CarTypeInfo, pCarSpecs)          == 1368
     && sizeof(WheelInfo) == 32 && sizeof(TireInfo) == 32
     && sizeof(SuspensionInfo) == 32 && sizeof(DriveTrainInfo) == 64
     && sizeof(RigidBodyInfo) == 80 && sizeof(AeroInfo) == 16
     && sizeof(ControlInfo) == 48 && sizeof(CarSpecs) == 28
     && offsetof(SoundInfo, Prefix) == 38 && offsetof(SoundInfo, Volume) == 80
     && sizeof(SoundInfo) == 144
     ) ? 1 : -1];
#endif

// The six string accessors, retail's 0x00187eb8 .. 0x00187f78. Five of
// them read an id out of pCarSpecs and hand it to the translated-string
// table; GetManufacturerName instead passes the *string* at byte 192 to
// the by-name overload, so it is the only one that does not touch
// pCarSpecs.
//
//   0x00187eb8  the full name, +20. Its bytes are the demo's GetShortName,
//               which read +20 of the demo's shorter record.
//   0x00187ed8  the short name, +24; not in the demo. RenderHud's
//               leaderboard shows it.
//   0x00187f18  GetCarSpec0To60, +4
//   0x00187f38  GetCarSpecTopSpeed(units): +12 for 1 (metric), +8 for 0,
//               and id 0 for anything else
//   0x00187f78  GetCarSpecBHP, +16
//
// The port takes the table as an argument rather than reaching for a
// global, so the cross-checker can drive it. GetTranslatedString(int) is
// 0x0020b0e0 and maps to langtab_get(); GetTranslatedString(const char *)
// is 0x0020b090 and maps to langtab_get_english().
// langtab_get returns a pointer into the pool that is NOT NUL-terminated,
// so the length comes back separately; these pass that straight through
// rather than copying. outLen may not be NULL.
const char *cartypeinfo_get_full_name(const CarTypeInfo *ct,
                                      const LangTable *t,
                                      size_t *outLen);
const char *cartypeinfo_get_short_name(const CarTypeInfo *ct,
                                       const LangTable *t,
                                       size_t *outLen);
const char *cartypeinfo_get_car_spec_0_to_60(const CarTypeInfo *ct,
                                             const LangTable *t,
                                             size_t *outLen);
const char *cartypeinfo_get_car_spec_top_speed(const CarTypeInfo *ct,
                                               int32_t units,
                                               const LangTable *t,
                                               size_t *outLen);
const char *cartypeinfo_get_car_spec_bhp(const CarTypeInfo *ct,
                                         const LangTable *t,
                                         size_t *outLen);

// The odd one out. It does not touch pCarSpecs: it hands the *string* at
// byte 192 to the by-name overload (0x0020b090), which in the port means
// hashing it with bStringHash and going through langtab_get_english. That
// overload's caveat applies -- see langtab.h.
const char *cartypeinfo_get_manufacturer_name(const CarTypeInfo *ct,
                                              const LangTable *t,
                                              size_t *outLen);

// 0x001804c0. Returns 0 when there are no skins -- note that is the
// *return register cleared before the branch*, not AvailableSkins[0]. With
// skins it is AvailableSkins[bRandomI(NumAvailableSkins, &seed)], read as
// a signed byte. The seed is the image's global at gp-15456.
extern uint32_t CarTypeInfoSkinSeed;

int32_t cartypeinfo_get_random_skin(const CarTypeInfo *ct);

// GetNumSkins (retail 0x001884b8, not in the demo): 1 for a cop, and
// NumAvailableSkins, a signed byte, for the rest.
int32_t cartypeinfo_get_num_skins(const CarTypeInfo *ct);

// GetSkinNumber (retail 0x001884d8, not in the demo): a cop's one skin is
// 1 in English and 2 in any other language -- or before one is chosen,
// at -1 -- and the rest have AvailableSkins[i % NumAvailableSkins]. With
// no skins the console's divide traps; the port's would too, and nothing
// asks: GetNumSkins is 0 then.
int32_t cartypeinfo_get_skin_number(const CarTypeInfo *ct, int32_t i);

// TheLanguageManager's CurrLanguage (0x0031c1c8), which GetSkinNumber
// reads for a cop. The port's language is the flow's (gameflow.h), so
// this asks for it; NULL reads as 0, English.
extern int32_t (*gCurrLanguageFn)(void);

// 0x001801c0, a free function rather than a method:
//
//     addiu v1,zero,1376 ; lw v0,-21184(gp) ; mult a0,a0,v1 ; addu v0,v0,a0
//
// so it is `CarTypeInfoArray[type]` with the stride written out as an
// immediate. That immediate is the best evidence in the image that the
// record is 1376 bytes: the compiler emitted sizeof(CarTypeInfo) as a
// literal, independently of the .mdebug dump the layout above came from,
// and the two agree.
//
// There is no bounds check. The array is the global at 0x00323930.
extern const CarTypeInfo *CarTypeInfoArray;

const CarTypeInfo *cartypeinfo_get(int32_t carType);

// ------------------------------------------------------------ the skins

// SkinInfo, 64 bytes (.mdebug): one paint job of one car, from the car
// data's skin table. The render info reads LightMaterialNameHash.
typedef struct SkinInfo {
    int32_t   TheCarType;                   //  0  5CarType
    int32_t   SkinNumber;                   //  4
    char      PrettyName[32];               //  8
    int32_t   PaintType;                    // 40
    uint32_t  LightMaterialNameHash;        // 44
    uint32_t  ColourSwatchHash;             // 48
    int32_t   Pad1;                         // 52
    int32_t   Pad2;                         // 56
    int32_t   pad3;                         // 60
} SkinInfo;                                 // 64

// The skin table and its length: the demo's 0x00323934 and 0x00323938,
// retail's gp-20612 and gp-20608. Set up by the car data loader, which is
// not ported.
extern SkinInfo *SkinInfoTable;
extern int32_t   NumSkinInfo;

// GetSkinInfo(CarType, int, int), retail 0x00188180 (the demo's
// 0x001801f8): the first entry with that car and that skin number. With
// none, the table's first entry when `use_default` is set and NULL when
// it is not -- the first entry even when the table is empty.
SkinInfo *cartypeinfo_get_skin_info(int32_t car_type, int32_t skin_number,
                                    int use_default);

// UsedCarTextureInfo, 172 bytes (.mdebug): the name hashes of the
// textures one car in one skin draws with. The Mapped hashes are the
// names the car's solids carry; the Replace ones are what the render
// info's replacement tables swap in for them. TexturesToLoad lists the
// ones the car needs loaded, NumTexturesToLoad of them.
typedef struct UsedCarTextureInfo {
    uint32_t  TexturesToLoad[16];           //   0
    int32_t   NumTexturesToLoad;            //  64
    uint32_t  MappedSkinHash;               //  68
    uint32_t  MappedSkinBHash;              //  72
    uint32_t  MappedDashSkinHash;           //  76
    uint32_t  MappedLightHash[5];           //  80
    uint32_t  MappedTireHash;               // 100
    uint32_t  MappedTireBlurHash;           // 104
    uint32_t  MappedLicensePlateHash;       // 108
    uint32_t  ReplaceSkinHash;              // 112
    uint32_t  ReplaceSkinBHash;             // 116
    uint32_t  ReplaceDashSkinHash;          // 120
    uint32_t  ReplaceHeadlightHash[3];      // 124
    uint32_t  ReplaceBrakelightHash[3];     // 136
    uint32_t  ReplaceReverselightHash[3];   // 148
    uint32_t  ReplaceTireHash;              // 160
    uint32_t  ReplaceTireBlurHash;          // 164
    uint32_t  ShadowHash;                   // 168
} UsedCarTextureInfo;                       // 172

typedef char cartypeinfo_skin_check[
    (sizeof(SkinInfo) == 64 && offsetof(SkinInfo, LightMaterialNameHash) == 44
     && sizeof(UsedCarTextureInfo) == 172
     && offsetof(UsedCarTextureInfo, MappedLightHash) == 80
     && offsetof(UsedCarTextureInfo, ReplaceSkinHash) == 112
     && offsetof(UsedCarTextureInfo, ReplaceHeadlightHash) == 124
     && offsetof(UsedCarTextureInfo, ShadowHash) == 168) ? 1 : -1];

struct RideInfo;

// GetUsedCarTextureInfo(UsedCarTextureInfo *, RideInfo *, int), retail
// 0x00188790 (the demo's 0x00180768). Every hash is bStringHash of a name
// made from the car's BaseModelName, save the Replace tire and tire blur,
// which are made from its CarTypeName:
//     MappedSkin      %s_SKIN1            MappedSkinB     %s_SKIN1B
//     ReplaceSkin     %s_SKIN<skin>       ReplaceSkinB    %s_SKIN<skin>B
//     MappedDashSkin  %s_DASHSKIN1        ReplaceDashSkin %s_DASHSKIN<skin>
//     MappedLight     %s_HEADLIGHT_LEFT, _RIGHT, %s_BRAKELIGHT_LEFT,
//                     _RIGHT, %s_REVERSELIGHT
//     ReplaceHeadlight    %s_HEADLIGHT, _ON, _DAMAGE0, and the same for
//     ReplaceBrakelight   BRAKELIGHT; ReplaceReverselight is
//                         %s_REVERSELIGHT, _ON, and REVERSELIGHT again
//     Shadow          %s_SHADOWFE in the front end, %s_SHADOWIG in game
//     tire, blur      %s_TIRE, %s_WHEEL_BLUR; LicensePlate %s_LICENSE_PLATE
// with the skin number read as a signed byte. The dash pair is 0 for a
// ride without a dash, and ReplaceSkinB is 0 in the front end, where
// `front_end` is set. The textures to load are, in order: ReplaceSkin,
// ReplaceSkinB (not in the front end), ReplaceDashSkin (with a dash), the
// nine Replace lights, Shadow, the Replace tire and blur, and the
// licence plate -- at most 16.
void cartypeinfo_get_used_car_texture_info(UsedCarTextureInfo *u,
                                           const struct RideInfo *ride,
                                           int front_end);

// CarTypeInfoIterator::Reset (0x001810c8) is `sw zero,8(a0)` and nothing
// else; the rest of that class is header-inline and was folded into its
// callers, so there is no layout to recover and one field to zero. Not
// ported -- it would be a guess wearing a function's name.

#endif
