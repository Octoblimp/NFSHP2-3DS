// logwriter -- nfshp2_debug.txt, written by a thread of its own.
//
// A line written to the SD card as it is logged, flushed, from the main loop,
// costs a New 3DS XL's frame 50-60 ms, and 150-240 ms while the card is slow:
// a hitch for each log line. An emulator writes them in no time, so Azahar
// never shows it.
//
// Now a line is copied into a ring and the writer thread puts it on the
// card and flushes, on a core of its own where there is one. The main
// loop only waits when the ring is full, which a race's few KB a second
// never makes it. The file still has every line, in order; what the card
// has not got yet when the app is killed is the last moment's.
//
// The writer gathers two seconds of lines at a time and writes whole 512-byte
// sectors, the part-sector tail held for the next batch (five seconds at
// most), through a 32 KB FILE buffer. And only when sdmc:/nfshp2_config.txt
// says "DebugLog 1": main.c opens no log otherwise (configitems.h).

#ifndef LOGWRITER_H
#define LOGWRITER_H

#include <stddef.h>
#include <stdio.h>

// The writer, over `f` (already open). With no thread, lines are written
// in place, as before.
void logwriter_start(FILE *f);

// One line's bytes into the ring, its newline included. Any thread.
void logwriter_put(const char *s, size_t n);

// Has the writer write everything put so far, the tail as well, without
// waiting for it: a watchdog's report. Any thread.
void logwriter_flush_soon(void);

// Waits until everything put so far is on the card. Not on the writer.
void logwriter_drain(void);

// Writes everything put so far, ends the writer and waits for it, before
// exit() frees the heap its stack is in (main.c's atexit; threadguard.h
// has the crash). Lines after are written in place. Not on the writer.
void logwriter_stop(void);

#endif
