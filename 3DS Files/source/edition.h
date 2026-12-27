// Which edition this build is (the Makefile's MODEL).
//
// One source folder makes two programs. NFS_O3DS is 1 in the Old 3DS's
// (NFSHP2-O3DS) and 0 in the New 3DS's (NFSHP2-3DS). Whatever the Old 3DS
// needs done differently is behind it, so the New 3DS's build compiles to
// what it was. docs/formats/old3ds-mode.md lists every such place.
#ifndef EDITION_H
#define EDITION_H

#ifndef NFS_O3DS
#define NFS_O3DS 0
#endif

// The Old 3DS edition's sizes on the screen, which pick a model's level of
// detail, against retail's: the PS2 draws 448 lines and the 3DS 240.
#define OLD3DS_PIXEL_SCALE 0.6f

// The same for the trackside scenery in the race's view and its mirror. The
// cars' reflections keep the one above: their view is so small that less
// leaves them without trees, and the paint shows it.
#define OLD3DS_SCENERY_SCALE 0.3f

// How much of core 1, the system's, the app keeps for itself, in percent
// (APT_SetAppCpuTimeLimit). GSP runs there, and every list handed to the GPU
// is a request to it. On an Old 3DS a share of 80 makes those requests take
// 13 ms a frame, against 0.1 on a New 3DS, so the Old 3DS edition keeps the
// least there is, and nothing of the game's may lean on that core: the menus'
// panel movie decodes on the game's own (avimovie.c).
#define CORE1_PERCENT       (NFS_O3DS ? 5 : 80)

// Cars nearer the camera than this, in metres, keep retail's sizes: the
// player's own above all.
#define OLD3DS_CAR_NEAR 12.0f

#endif
