// Host harness for a local wireless race's setup (netrace.c).
//
// Builds "3DS Files/source/netrace.c" with the flow and its popups
// (gameflow.c, bpopup.c) and runs up to eight consoles of it in one
// process, each with its own flow, its own NetRace (netrace_bind) and its
// own copy of the game's globals netrace.c reaches -- TheRaceParameters,
// DriverInfoTable, TheRaceEvent, Fred, the seats past the second (TheRaceSeats,
// FredSeats), bDefaultSeed and the selected rides -- swapped in for its turn each frame. Console 0 hosts; console p
// is place p. Between them is a fake of the link: reliable and in order,
// each message a few frames on the way, the host's peers numbered the
// other way round from the places.
//
// The game is a fake too: StartRace builds a driver table of the players,
// then the AI racers, each drawing a ride from bDefaultSeed; Fred's settings go into the race's
// parameters, and a knockout points the event's state at its aOldState.
// A load takes the scenario's frames, the loop stalled for most of them,
// and draws a different count of randoms on each console; at its end it
// asks netrace_hold, as trackflow's Part6 does.
//
// Each scenario starts every console on "Select Car" with "Local Wireless"
// under it, as the lobby leaves them, calls netrace_begin, and then plays its
// events: a car chosen, the host's start on Select Track, A or B, a console
// gone (powered off), a link taken down, the race's end (netrace_end; racing,
// netstep has given the link its own timeout back by then), the frontend's
// load after it, the event's next race's (the same next race on every console,
// which loads and holds again), a console gone restarted (its game from the
// start, its lobby joined to the host in its place again), or the hold for one
// loading after a restart over (the host's fake netstep gives it up).
//
// After its end a console's fake netstep is busy for the scenario's
// frames (NetRaceNet.busy, netstep_ending): the host sends each client
// its last frames (0x17) and reads the clients' messages of the race; a
// client sends its stop (0x16) and reads nothing. The race's own first
// messages (0x20, 0x21) are read by then. Checked each frame, with a
// FAULT for each found:
//
//   - one popup at most, and only on "Wireless Race", its parent that
//     screen, the memory card's look, the lobby's title, every port's, no
//     buttons, BACK the way out, and back at once after A;
//   - the host's line: "Waiting for a car from:" and each client still on
//     whose car it has not got (or got back), in place order; a client's:
//     the host's name in "Waiting for $NAME to start the race."; and the
//     host on that screen only while it waits;
//   - B on it the cancel sound, A none;
//   - the link's patience NETRACE_PATIENCE_MS from the start on, racing
//     too (the race's to give back), and its own back with the lobby;
//   - no message past WL_MSG_MAX, none to a peer that is not there;
//   - GO only once every console racing and still on has loaded and held,
//     once to each, and a console racing only after its load;
//   - at the race's end, a racing console's stage NR_ENDED, the link's
//     patience NETRACE_PATIENCE_MS again for the way back, and the lobby
//     told once (lobby_back_next); at any other stage, or a second time,
//     nothing; off once the frontend loads;
//   - nothing of netrace's read or sent while its console is busy, so a
//     client's LOADED comes after its stop and the host's GO after its
//     last frames; one LOADED a race;
//   - nothing of the lobby's read after the end: the host's BACK (0x18),
//     sent each client when it is at the frontend, still there at the
//     end;
//   - a console back after a restart: its REJOIN only from one
//     restarted; the host's RESUME only to a REJOIN, once each, one byte
//     (refused) past the event's first race, when the host is not racing
//     or when netstep will not have it back, else the consoles, its place
//     and Start's mode; netstep asked by the host alone, for a place
//     racing that restarted; the console's lobby reading nothing but the
//     host's frames before the answer; its race from its lobby, the lobby
//     under it to come back to; GO once it has loaded, the race's records
//     after it; one given up on as it loads sent off the network, before
//     its GO and with netstep done with it; a setup it cannot take the
//     lobby's to say, once, on the lobby with netrace off; its link on
//     netrace's patience from the host's answer while netstep has it
//     back, the link's own given back once, two frames at most after it
//     has caught up; netrace_back_in at each GO, 1 only in the race it
//     came back into;
//
// and at the end:
//
//   - each console's screen, racing or not, its stage, and its log lines
//     in order; no place driving where nothing was built or taken; a
//     load while racing (a restart) not held; nothing said with no
//     wireless race;
//   - the race's first messages, the host's and each client's, left
//     unread for the race (37d's), and none of the last race's left
//     before them;
//   - a client that lost the host racing on its own seed as it held;
//   - each racing client's race as the host's at the last GO: the
//     parameters (but
//     for its own display settings, with the host's two cameras), the
//     driver table (each character its own console's), the event (its own
//     tree, and its own state unless the event's is in it), Fred's game
//     type and players, the driver of each place, and the seed;
//   - the host's table: a player for each console racing, in the order of
//     their places, in its car with its settings; of three or more, only
//     the console's own car dents; the drivers as the scenario says;
//   - the input delay: asked for once with the longest trip to a client
//     still on and the places racing, and the same on every console;
//   - the host's second player's ride and settings as they were.
//
//     scenario <name>
//     [<console>] <the flow's trace, netrace's log, the fake's calls>
//     faults <n>                   (after every scenario)
//     total faults <n>
//
// Usage: netrace_test [scenario]...      (no argument runs them all)

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bmath.h"
#include "bpopup.h"
#include "fred.h"
#include "fredrace.h"
#include "gameflow.h"
#include "langtab.h"
#include "lobby.h"
#include "netrace.h"
#include "portlang.h"
#include "race.h"
#include "raceevent.h"
#include "raceparams.h"

#define SIXTIETH   (1.0f / 60.0f)
#define MAXC       WIRELESS_MAX_CONSOLES
#define MAX_EVENTS 24
#define MAX_EXPECT 24
#define LOG_MAX    160
#define PIPE_MAX   64
#define NUM_CHARS  16
#define STALL      20    // a loading console's loop runs one frame in this

// ------------------------------------------- the game's, netrace.c's view

RaceParameters   TheRaceParameters;
DriverInfo       DriverInfoTable[RACE_PARAMETERS_MAX_DRIVERS];
RaceEvent        TheRaceEvent;
FrontendDatabase Fred;
RaceSeats        TheRaceSeats;
FrontendPlayerInfo FredSeats[RACE_MAX_PLAYERS - 2];

static RideInfo g_rides[RACE_MAX_PLAYERS];   // Fred's players' selected rides

// ------------------------------------------------------------ scenarios

typedef struct {
    int         frame;
    int         console;
    const char* what;   // "car", "start", "A", "B", "gone", "off", "end",
                        // "front" (loading it), "infront" (in it), "next",
                        // "boot" (one gone restarted), "holdover" (the
                        // host's netstep gives the place up as it loads)
} Event;

typedef struct {
    const char* name;
    int         frames;
    int         consoles;
    int         language;
    int32_t     gameType;          // the host's Fred.GameType
    int32_t     numAI;             // the host's NumAICars, before
    int         cpu;               // the host's CPU racers, the lobby's
    int         delay;             // a message's most frames on the way
    int         load[MAXC];        // each console's load, in frames
    const char* names[MAXC];       // UTF-8
    Event       ev[MAX_EVENTS];
    int         corrupt;           // the setup's version broken on the way;
                                   // 2: only one sent racing
    const char* endScreen[MAXC];   // NULL: a console gone, not checked
    int         racing[MAXC];
    const char* drivers;           // each place's, "0 1 2"; NULL none
    const char* expect[MAX_EXPECT];   // "<console>|<line's start>"
    int         busy[MAXC];        // frames netstep_ending after an end
    int         noRejoin;          // netstep will not have one restarted
    int         slowSetup;         // frames more a setup sent racing takes
} Scenario;

// One console: no lobby's Start, a race of its own.
#define OFFLINE (S->consoles < 2)

#define TWO   { "hp2host", "hp2join1" }
#define THREE { "hp2host", "hp2join1", "hp2join2" }
#define EIGHT { "hp2host", "hp2join1", "hp2join2", "hp2join3", "hp2join4", \
                "hp2join5", "hp2join6", "hp2join7" }

static const Scenario kScenarios[] = {
    // Two: the client's car in before the host's start, which builds at
    // once; the client takes it, both load, the host waits for the
    // client's, and GO.
    { "two", 700, 2, LANG_EN, 1, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}}, 0,
      {"Racing", "Racing"}, {1, 1}, "0 1",
      {"0|netrace: begin, place 0 of 2", "1|netrace: begin, place 1 of 2",
       "1|netrace: car sent, type 8 skin 1, transmission 1",
       "0|netrace: place 1's car, type 8 skin 1, transmission 1",
       "0|netrace: the host's start, type 3 skin 0, transmission 0",
       "0|netrace: built, track 7, 2 drivers, 2 players",
       "1|netrace: setup taken, track 7, 2 drivers, driver 1",
       "0|netrace: loaded, holding for the rest",
       "1|netrace: loaded, holding for the host",
       "0|netrace: place 1 loaded", "0|netrace: go, seed",
       "1|netrace: go, seed"}, {0}, 0, 0 },

    // The host's start first: it waits for both, the line shrinking as
    // the cars come; A on it only puts it back.
    { "host_waits", 900, 3, LANG_EN, 1, 1, 0, 4, {100, 150, 90}, THREE,
      {{20, 0, "car"}, {40, 0, "start"}, {60, 0, "A"}, {100, 1, "car"},
       {300, 2, "car"}}, 0,
      {"Racing", "Racing", "Racing"}, {1, 1, 1}, "0 1 2",
      {"0|netrace: wait Waiting for a car from:@hp2join1@hp2join2",
       "0|netrace: place 1's car",
       "0|netrace: wait Waiting for a car from:@hp2join2",
       "0|netrace: place 2's car",
       "0|netrace: built, track 7, 3 drivers, 3 players",
       "2|netrace: setup taken, track 7, 3 drivers, driver 2",
       "0|netrace: go, seed"}, {0}, 0, 0 },

    // A client's car taken back with B, and sent again after the host's
    // start.
    { "client_back", 900, 2, LANG_EN, 1, 2, 0, 3, {80, 80}, TWO,
      {{30, 1, "car"}, {100, 1, "B"}, {110, 0, "car"}, {150, 0, "start"},
       {250, 1, "car"}}, 0,
      {"Racing", "Racing"}, {1, 1}, "0 1",
      {"1|netrace: car sent", "1|netrace: wait Waiting for hp2host to "
       "start the race.", "1|netrace: back to car select",
       "0|netrace: place 1 took its car back",
       "0|netrace: wait Waiting for a car from:@hp2join1",
       "1|netrace: car sent", "1|netrace: wait Waiting for hp2host to "
       "start the race.", "0|netrace: built", "1|netrace: go, seed"}, {0}, 0, 0 },

    // The host's B on its wait: back to Select Track, where a car coming
    // in builds nothing until the next start.
    { "host_back", 900, 2, LANG_EN, 1, 2, 0, 3, {80, 80}, TWO,
      {{20, 0, "car"}, {40, 0, "start"}, {80, 0, "B"}, {120, 1, "car"},
       {200, 0, "start"}}, 0,
      {"Racing", "Racing"}, {1, 1}, "0 1",
      {"0|netrace: wait Waiting for a car from:@hp2join1",
       "0|netrace: back to track select", "0|netrace: place 1's car",
       "0|netrace: the host's start", "0|netrace: built"}, {0}, 0, 0 },

    // Eight players, no AI racers; cars and loads all over the place. A "$N" in a name stays in the lines made
    // of it.
    { "eight", 1500, 8, LANG_EN, 1, 2, 0, 6,
      {200, 90, 400, 60, 300, 250, 120, 350},
      { "hp2host", "hp2join1", "hp2join2", "hp2$Njoin3", "hp2join4",
        "hp2join5", "hp2join6", "hp2join7" },
      {{50, 3, "car"}, {60, 0, "car"}, {70, 6, "car"}, {90, 0, "ai0"},
       {100, 0, "start"},
       {120, 1, "car"}, {130, 7, "car"}, {200, 2, "car"}, {210, 5, "car"},
       {400, 4, "car"}}, 0,
      {"Racing", "Racing", "Racing", "Racing", "Racing", "Racing",
       "Racing", "Racing"}, {1, 1, 1, 1, 1, 1, 1, 1},
      "0 1 2 3 4 5 6 7",
      {"0|netrace: 6 AI racers",
       "0|netrace: wait Waiting for a car from:@hp2join1@hp2join2@hp2join4"
       "@hp2join5@hp2join7",
       "0|netrace: built, track 7, 8 drivers, 8 players",
       "5|netrace: setup taken, track 7, 8 drivers, driver 5",
       "0|netrace: go, seed", "4|netrace: go, seed"}, {0}, 0, 0 },

    // A client gone before its car: the race goes on without it, the next
    // the second player.
    { "client_gone_before", 800, 3, LANG_EN, 1, 3, 0, 3, {80, 80, 80}, THREE,
      {{50, 1, "gone"}, {60, 2, "car"}, {70, 0, "car"}, {100, 0, "start"}},
      0, {"Racing", NULL, "Racing"}, {1, 0, 1}, "0 -1 1",
      {"0|netrace: place 1 (hp2join1) is gone",
       "0|netrace: built, track 7, 2 drivers, 2 players",
       "2|netrace: setup taken, track 7, 2 drivers, driver 1"}, {0}, 0, 0 },

    // One gone after its car, before the start: not in the race.
    { "gone_with_car", 800, 3, LANG_EN, 1, 3, 0, 3, {80, 80, 80}, THREE,
      {{30, 1, "car"}, {40, 2, "car"}, {100, 1, "gone"}, {110, 0, "car"},
       {150, 0, "start"}}, 0,
      {"Racing", NULL, "Racing"}, {1, 0, 1}, "0 -1 1",
      {"0|netrace: place 1's car", "0|netrace: place 2's car",
       "0|netrace: place 1 (hp2join1) is gone",
       "0|netrace: built, track 7, 2 drivers, 2 players"}, {0}, 0, 0 },

    // One of two the host waits for gone: the line loses it, and the
    // other's car builds the race.
    { "gone_of_two_waited", 900, 4, LANG_EN, 1, 2, 0, 3, {80, 80, 80, 80},
      { "hp2host", "hp2join1", "hp2join2", "hp2join3" },
      {{30, 1, "car"}, {35, 0, "car"}, {40, 0, "start"}, {100, 2, "gone"},
       {300, 3, "car"}}, 0,
      {"Racing", "Racing", NULL, "Racing"}, {1, 1, 0, 1}, "0 1 -1 2",
      {"0|netrace: wait Waiting for a car from:@hp2join2@hp2join3",
       "0|netrace: place 2 (hp2join2) is gone",
       "0|netrace: wait Waiting for a car from:@hp2join3",
       "0|netrace: built, track 7, 3 drivers, 3 players"}, {0}, 0, 0 },

    // The last client gone on the frame of the host's start.
    { "all_gone_at_start", 300, 2, LANG_EN, 1, 3, 0, 3, {80, 80}, TWO,
      {{20, 0, "car"}, {60, 1, "gone"}, {60, 0, "start"}}, 0,
      {"Local Wireless", NULL}, {0, 0}, NULL,
      {"0|netrace: the host's start",
       "0|netrace: place 1 (hp2join1) is gone",
       "0|netrace: every other console is gone",
       "0|lobby: notice The link to hp2join1 was lost."}, {0}, 0, 0 },

    // One gone while the host waits for its car: built with the rest.
    { "client_gone_waiting", 800, 3, LANG_EN, 1, 1, 0, 3, {80, 80, 80}, THREE,
      {{30, 1, "car"}, {50, 0, "car"}, {60, 0, "start"}, {150, 2, "gone"}},
      0, {"Racing", "Racing", NULL}, {1, 1, 0}, "0 1 -1",
      {"0|netrace: wait Waiting for a car from:@hp2join2",
       "0|netrace: place 2 (hp2join2) is gone",
       "0|netrace: built, track 7, 2 drivers, 2 players"}, {0}, 0, 0 },

    // The only client gone while the host waits: back to the lobby, which
    // says so.
    { "all_gone", 400, 2, LANG_EN, 1, 3, 0, 3, {80, 80}, TWO,
      {{20, 0, "car"}, {40, 0, "start"}, {100, 1, "gone"}}, 0,
      {"Local Wireless", NULL}, {0, 0}, NULL,
      {"0|netrace: place 1 (hp2join1) is gone",
       "0|netrace: every other console is gone",
       "0|netrace: back to the lobby",
       "0|lobby: notice The link to hp2join1 was lost."}, {0}, 0, 0 },

    // And gone while the host is still on car select.
    { "all_gone_car_select", 300, 2, LANG_EN, 1, 3, 0, 3, {80, 80}, TWO,
      {{50, 1, "gone"}}, 0,
      {"Local Wireless", NULL}, {0, 0}, NULL,
      {"0|netrace: every other console is gone",
       "0|netrace: back to the lobby",
       "0|lobby: notice The link to hp2join1 was lost."}, {0}, 0, 0 },

    // The host gone while a client waits on "Wireless Race", or picks its
    // car: back to the lobby.
    { "host_gone_waiting", 400, 2, LANG_EN, 1, 3, 0, 3, {80, 80}, TWO,
      {{30, 1, "car"}, {100, 0, "gone"}}, 0,
      {NULL, "Local Wireless"}, {0, 0}, NULL,
      {"1|netrace: wait Waiting for hp2host to start the race.",
       "1|netrace: place 0 (hp2host) is gone",
       "1|netrace: back to the lobby",
       "1|lobby: notice The link to hp2host was lost."}, {0}, 0, 0 },
    { "host_gone_car_select", 400, 3, LANG_EN, 1, 3, 0, 3, {80, 80, 80}, THREE,
      {{50, 0, "gone"}}, 0,
      {NULL, "Local Wireless", "Local Wireless"}, {0, 0, 0}, NULL,
      {"1|netrace: back to the lobby",
       "1|lobby: notice The link to hp2host was lost.",
       "2|netrace: back to the lobby",
       "2|lobby: notice The link to hp2host was lost."}, {0}, 0, 0 },

    // The host gone while a client loads: it races alone at its hold.
    { "host_gone_loading", 900, 2, LANG_EN, 1, 3, 0, 3, {100, 300}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {250, 0, "gone"}},
      0, {NULL, "Racing"}, {0, 1}, NULL,
      {"1|netrace: setup taken", "1|netrace: loaded, holding for the host",
       "1|netrace: the host is gone; racing alone",
       "1|netrace: go, seed"}, {0}, 0, 0 },

    // A client gone while it loads: GO when the other has loaded.
    { "client_gone_loading", 900, 3, LANG_EN, 1, 0, 0, 3, {100, 200, 400},
      THREE,
      {{30, 1, "car"}, {35, 2, "car"}, {40, 0, "car"}, {80, 0, "start"},
       {200, 2, "gone"}}, 0,
      {"Racing", "Racing", NULL}, {1, 1, 0}, "0 1 2",
      {"0|netrace: built, track 7, 3 drivers, 3 players",
       "0|netrace: place 2 (hp2join2) is gone", "0|netrace: place 1 loaded",
       "0|netrace: go, seed", "1|netrace: go, seed"}, {0}, 0, 0 },

    // Lap Knockout: the fake event's state is its own aOldState.
    { "knockout", 700, 3, LANG_EN, 4, 0, 0, 3, {120, 260, 200}, THREE,
      {{30, 1, "car"}, {32, 2, "car"}, {40, 0, "car"}, {80, 0, "start"}},
      0, {"Racing", "Racing", "Racing"}, {1, 1, 1}, "0 1 2",
      {"0|netrace: 1 AI racers",
       "0|netrace: built, track 7, 3 drivers, 3 players",
       "1|netrace: setup taken, track 7, 3 drivers, driver 1",
       "2|netrace: setup taken, track 7, 3 drivers, driver 2"}, {0}, 0, 0 },

    // A setup that is not this build's: the client back to the lobby; the
    // host, its client gone, races alone.
    { "bad_setup", 700, 2, LANG_EN, 1, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}}, 1,
      {"Racing", "Local Wireless"}, {1, 0}, "0 1",
      {"1|netrace: the setup is not this build's",
       "1|netrace: back to the lobby",
       "1|lobby: notice The link to hp2host was lost.",
       "0|netrace: place 1 (hp2join1) is gone", "0|netrace: go, seed"}, {0}, 0, 0 },

    // B on a client's car select: the lobby takes the link down, and the
    // host, alone, goes back to the lobby too.
    { "client_leaves", 300, 2, LANG_EN, 1, 3, 0, 3, {80, 80}, TWO,
      {{20, 0, "car"}, {40, 1, "B"}}, 0,
      {"Local Wireless", "Local Wireless"}, {0, 0}, NULL,
      {"1|lobby: link down", "1|netrace: the link is down",
       "0|netrace: place 1 (hp2join1) is gone",
       "0|netrace: every other console is gone",
       "0|lobby: notice The link to hp2join1 was lost."}, {0}, 0, 0 },

    // French, and names past ASCII.
    { "french", 800, 2, LANG_FR, 1, 3, 0, 3, {80, 120},
      {"H\xc3\xb4te", "Zo\xc3\xab"},
      {{20, 0, "car"}, {40, 0, "start"}, {200, 1, "car"}}, 0,
      {"Racing", "Racing"}, {1, 1}, "0 1",
      {"0|netrace: wait En attente de la voiture de :@Zo\xeb",
       "1|netrace: wait En attente du lancement de la course par H\xf4te.",
       "1|netrace: setup taken", "1|netrace: go, seed"}, {0}, 0, 0 },

    // The host's CPU racers: drawn by StartRace, in front of the two players,
    // and the third console behind them.
    { "cpu_two", 700, 2, LANG_EN, 3, 1, 3, 3, {120, 200}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}}, 0,
      {"Racing", "Racing"}, {1, 1}, "0 1",
      {"0|netrace: 3 AI racers, 3 CPU",
       "0|netrace: built, track 7, 5 drivers, 2 players",
       "1|netrace: setup taken, track 7, 5 drivers, driver 1",
       "0|netrace: go, seed", "1|netrace: go, seed"}, {0}, 0, 0 },
    { "cpu_three", 800, 3, LANG_EN, 3, 0, 2, 3, {120, 200, 160}, THREE,
      {{30, 1, "car"}, {32, 2, "car"}, {40, 0, "car"}, {80, 0, "start"}},
      0, {"Racing", "Racing", "Racing"}, {1, 1, 1}, "0 1 2",
      {"0|netrace: 3 AI racers, 2 CPU",
       "0|netrace: built, track 7, 5 drivers, 3 players",
       "2|netrace: setup taken, track 7, 5 drivers, driver 2",
       "0|netrace: go, seed", "2|netrace: go, seed"}, {0}, 0, 0 },

    // A console gone before its car: the CPU racers stay, the grid one
    // car shorter.
    { "cpu_gone", 900, 4, LANG_EN, 3, 2, 4, 3, {80, 80, 80, 80},
      { "hp2host", "hp2join1", "hp2join2", "hp2join3" },
      {{30, 1, "gone"}, {40, 2, "car"}, {50, 3, "car"}, {60, 0, "car"},
       {100, 0, "start"}}, 0,
      {"Racing", NULL, "Racing", "Racing"}, {1, 0, 1, 1}, "0 -1 1 2",
      {"0|netrace: 6 AI racers, 4 CPU",
       "0|netrace: place 1 (hp2join1) is gone",
       "0|netrace: built, track 7, 7 drivers, 3 players",
       "3|netrace: setup taken, track 7, 7 drivers, driver 2"}, {0}, 0, 0 },

    // Lap Knockout: a lap fewer than the cars, the CPU racers counted.
    { "cpu_lap_knockout", 800, 3, LANG_EN, 5, 0, 2, 3, {120, 200, 160},
      THREE,
      {{30, 1, "car"}, {32, 2, "car"}, {40, 0, "car"}, {80, 0, "start"}},
      0, {"Racing", "Racing", "Racing"}, {1, 1, 1}, "0 1 2",
      {"0|netrace: 3 AI racers, 2 CPU",
       "0|netrace: built, track 7, 5 drivers, 3 players",
       "1|netrace: setup taken, track 7, 5 drivers, driver 1"}, {0}, 0, 0 },

    // No wireless race: car select and track select as ever, the load not
    // held, and netrace silent.
    { "offline", 300, 1, LANG_EN, 1, 3, 0, 3, {80}, {"hp2host"},
      {{20, 0, "car"}, {40, 0, "start"}}, 0,
      {"Racing"}, {1}, NULL, {NULL}, {0}, 0, 0 },
    // ... its end too.
    { "offline_end", 300, 1, LANG_EN, 1, 3, 0, 3, {80}, {"hp2host"},
      {{20, 0, "car"}, {40, 0, "start"}, {250, 0, "end"}}, 0,
      {"Racing"}, {1}, NULL, {NULL}, {0}, 0, 0 },

    // The race's end: each console out of the race and the lobby next; the
    // host's again, and the client's while it loads, nothing.
    { "two_end", 800, 2, LANG_EN, 1, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {200, 1, "end"},
       {600, 0, "end"}, {620, 1, "end"}, {640, 0, "end"}}, 0,
      {"Racing", "Racing"}, {1, 1}, "0 1",
      {"0|netrace: go, seed", "1|netrace: go, seed",
       "0|netrace: the race is over", "1|netrace: the race is over"}, {0}, 0, 0 },
    // A client that lost the host and raced alone: its end the same.
    { "host_gone_end", 900, 2, LANG_EN, 1, 3, 0, 3, {100, 300}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {250, 0, "gone"},
       {800, 1, "end"}},
      0, {NULL, "Racing"}, {0, 1}, NULL,
      {"1|netrace: the host is gone; racing alone",
       "1|netrace: go, seed",
       "1|netrace: the race is over"}, {0}, 0, 0 },

    // The end, and the frontend after it on each: netrace off once it loads,
    // the client's a while after the host's.
    { "end_front", 900, 2, LANG_EN, 1, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {500, 0, "end"},
       {500, 1, "end"}, {560, 0, "front"}, {640, 1, "infront"}}, 0,
      {"Racing", "Racing"}, {1, 1}, "0 1",
      {"0|netrace: the race is over", "0|netrace: off, the frontend next",
       "1|netrace: the race is over", "1|netrace: off, the frontend next"},
      {40, 40}, 0, 0 },

    // The event's next race: both end on the race's frame, each loads the next
    // in its own time and holds; GO again, on the host's seed as it is then.
    { "next_race", 1400, 2, LANG_EN, 4, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {500, 0, "end"},
       {502, 1, "end"}, {560, 0, "next"}, {600, 1, "next"}}, 0,
      {"Racing", "Racing"}, {1, 1}, "0 1",
      {"0|netrace: go, seed", "1|netrace: go, seed",
       "0|netrace: the race is over", "1|netrace: the race is over",
       "0|netrace: race 2 loaded", "0|netrace: loaded, holding for the rest",
       "1|netrace: race 2 loaded", "1|netrace: loaded, holding for the host",
       "0|netrace: place 1 loaded", "0|netrace: go, seed",
       "1|netrace: go, seed"},
      {40, 40}, 0, 0 },

    // The host's last frames served long (a client's stop unheard, 10 s):
    // the client loads and holds, and GO waits for the host's end.
    { "next_host_busy", 1600, 2, LANG_EN, 4, 3, 0, 3, {120, 100}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {500, 0, "end"},
       {500, 1, "end"}, {520, 0, "next"}, {520, 1, "next"}}, 0,
      {"Racing", "Racing"}, {1, 1}, "0 1",
      {"1|netrace: loaded, holding for the host",
       "0|netrace: loaded, holding for the rest",
       "0|netrace: place 1 loaded", "0|netrace: go, seed",
       "1|netrace: go, seed"},
      {600, 10}, 0, 0 },

    // A client still saying its stop when its next race has loaded: its
    // LOADED waits for the stop said, and GO for it.
    { "next_client_busy", 1600, 2, LANG_EN, 4, 3, 0, 3, {80, 60}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {500, 0, "end"},
       {500, 1, "end"}, {505, 0, "next"}, {505, 1, "next"}}, 0,
      {"Racing", "Racing"}, {1, 1}, "0 1",
      {"1|netrace: loaded, holding for the host",
       "0|netrace: place 1 loaded", "0|netrace: go, seed",
       "1|netrace: go, seed"},
      {10, 400}, 0, 0 },

    // Three: the console in an AI racer's place loads last.
    { "next_three", 1600, 3, LANG_EN, 4, 0, 0, 3, {120, 260, 200}, THREE,
      {{30, 1, "car"}, {32, 2, "car"}, {40, 0, "car"}, {80, 0, "start"},
       {600, 0, "end"}, {600, 1, "end"}, {601, 2, "end"},
       {650, 0, "next"}, {660, 1, "next"}, {760, 2, "next"}}, 0,
      {"Racing", "Racing", "Racing"}, {1, 1, 1}, "0 1 2",
      {"0|netrace: race 2 loaded", "0|netrace: place 1 loaded",
       "0|netrace: place 2 loaded", "0|netrace: go, seed",
       "2|netrace: go, seed"},
      {30, 30, 30}, 0, 0 },

    // A client gone while the next race loads: GO when the rest have.
    { "next_client_gone", 1600, 3, LANG_EN, 4, 0, 0, 3, {120, 260, 200},
      THREE,
      {{30, 1, "car"}, {32, 2, "car"}, {40, 0, "car"}, {80, 0, "start"},
       {600, 0, "end"}, {600, 1, "end"}, {600, 2, "end"},
       {650, 0, "next"}, {650, 1, "next"}, {650, 2, "next"},
       {700, 2, "gone"}}, 0,
      {"Racing", "Racing", NULL}, {1, 1, 0}, "0 1 2",
      {"0|netrace: race 2 loaded", "0|netrace: place 2 (hp2join2) is gone",
       "0|netrace: place 1 loaded", "0|netrace: go, seed",
       "1|netrace: go, seed"},
      {30, 30, 30}, 0, 0 },

    // The host gone while the next race loads: the client races alone at
    // its hold.
    { "next_host_gone", 1400, 2, LANG_EN, 4, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {500, 0, "end"},
       {500, 1, "end"}, {540, 0, "next"}, {540, 1, "next"},
       {600, 0, "gone"}}, 0,
      {NULL, "Racing"}, {0, 1}, NULL,
      {"1|netrace: race 2 loaded", "1|netrace: loaded, holding for the host",
       "1|netrace: the host is gone; racing alone", "1|netrace: go, seed"},
      {30, 30}, 0, 0 },

    // A next race, then its end, and the frontend: the lobby told twice.
    { "next_then_front", 2000, 2, LANG_EN, 4, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {500, 0, "end"},
       {500, 1, "end"}, {540, 0, "next"}, {540, 1, "next"},
       {1400, 0, "end"}, {1400, 1, "end"}, {1500, 0, "front"},
       {1550, 1, "front"}}, 0,
      {"Racing", "Racing"}, {1, 1}, "0 1",
      {"0|netrace: race 2 loaded", "0|netrace: go, seed",
       "0|netrace: the race is over", "0|netrace: off, the frontend next",
       "1|netrace: race 2 loaded", "1|netrace: go, seed",
       "1|netrace: the race is over", "1|netrace: off, the frontend next"},
      {30, 30}, 0, 0 },

    // A console restarted mid-race, in an AI racer's place: back in through
    // its lobby, the setup again, its load, and GO on the race's seed; the
    // same race as the host's.
    { "restart", 1400, 3, LANG_EN, 1, 3, 0, 3, {120, 260, 200}, THREE,
      {{30, 1, "car"}, {32, 2, "car"}, {40, 0, "car"}, {80, 0, "start"},
       {500, 2, "gone"}, {600, 2, "boot"}}, 0,
      {"Racing", "Racing", "Racing"}, {1, 1, 1}, "0 1 2",
      {"0|netrace: go, seed", "2|netrace: go, seed",
       "2|netrace: back in the race, place 2 of 3; the setup next",
       "0|netrace: place 2 back after a restart; the setup again",
       "2|netrace: setup taken, track 7, 3 drivers, driver 2",
       "2|netrace: loaded, holding for the host",
       "0|netrace: place 2 loaded again; go, seed",
       "2|netrace: go, seed",
       "0|netrace: place 2 in step; its link's own patience"}, {0}, 0, 0 },

    // ... the second player's, in Lap Knockout: the event's state in it.
    { "restart_knockout", 1400, 2, LANG_EN, 4, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {450, 1, "gone"},
       {520, 1, "boot"}}, 0,
      {"Racing", "Racing"}, {1, 1}, "0 1",
      {"1|netrace: back in the race, place 1 of 2; the setup next",
       "0|netrace: place 1 back after a restart; the setup again",
       "1|netrace: setup taken, track 7", "0|netrace: place 1 loaded again",
       "1|netrace: go, seed"}, {0}, 0, 0 },

    // ... back in the event's first race, caught up, and on with the
    // rest to its next race: there, a console like any other.
    { "restart_then_next", 1500, 2, LANG_EN, 4, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {300, 1, "gone"},
       {360, 1, "boot"}, {800, 0, "end"}, {802, 1, "end"}, {860, 0, "next"},
       {900, 1, "next"}}, 0,
      {"Racing", "Racing"}, {1, 1}, "0 1",
      {"0|netrace: place 1 back after a restart; the setup again",
       "0|netrace: place 1 loaded again; go, seed", "1|netrace: go, seed",
       "0|netrace: place 1 in step; its link's own patience",
       "0|netrace: the race is over", "1|netrace: the race is over",
       "0|netrace: race 2 loaded", "1|netrace: race 2 loaded",
       "0|netrace: go, seed", "1|netrace: go, seed"},
      {40, 40}, 0, 0 },

    // Netstep will not have it back (the hold over, the records not kept):
    // refused, and its lobby takes the link down.
    { "restart_refused", 900, 2, LANG_EN, 1, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {500, 1, "gone"},
       {600, 1, "boot"}}, 0,
      {"Racing", "Local Wireless"}, {1, 0}, "0 1",
      {"0|netrace: place 1 back after a restart, in race 1; refused",
       "1|lobby: hp2host's race would not take this console back"},
      {0}, 1, 0 },

    // Lost in the event's next race: the setup kept is the first's, so
    // refused.
    { "restart_next_race", 1300, 2, LANG_EN, 4, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {500, 0, "end"},
       {502, 1, "end"}, {560, 0, "next"}, {600, 1, "next"},
       {950, 1, "gone"}, {1000, 1, "boot"}}, 0,
      {"Racing", "Local Wireless"}, {1, 0}, "0 1",
      {"0|netrace: race 2 loaded", "0|netrace: go, seed",
       "0|netrace: place 1 back after a restart, in race 2; refused",
       "1|netrace: race 2 loaded",
       "1|lobby: hp2host's race would not take this console back"},
      {40, 40}, 0, 0 },

    // Back as the host loads the event's next race (its REJOIN read at the
    // hold): refused, and GO once it is gone again.
    { "restart_next_load", 1100, 2, LANG_EN, 4, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {450, 1, "gone"},
       {500, 0, "end"}, {560, 0, "next"}, {600, 1, "boot"}}, 0,
      {"Racing", "Local Wireless"}, {1, 0}, "0 1",
      {"0|netrace: race 2 loaded",
       "0|netrace: place 1 back after a restart, in race 2; refused",
       "0|netrace: place 1 (hp2join1) is gone", "0|netrace: go, seed",
       "1|lobby: hp2host's race would not take this console back"},
      {40, 40}, 0, 0 },

    // Given up on as it loads (netstep's hold over): sent off the network;
    // at its hold it has lost the host and races alone.
    { "restart_given_up", 1200, 2, LANG_EN, 1, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {500, 1, "gone"},
       {600, 1, "boot"}, {700, 1, "holdover"}}, 0,
      {"Racing", "Racing"}, {1, 1}, "0 1",
      {"0|netrace: place 1 back after a restart; the setup again",
       "0|netrace: place 1 given up on as it loaded; sent away",
       "1|netrace: back in the race", "1|netrace: setup taken",
       "1|netrace: place 0 (hp2host) is gone",
       "1|netrace: the host is gone; racing alone", "1|netrace: go, seed"},
      {0}, 0, 0 },

    // The setup sent again not this build's: the lobby says so, the link
    // down; the host races on.
    { "restart_bad_setup", 900, 2, LANG_EN, 1, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {500, 1, "gone"},
       {600, 1, "boot"}}, 2,
      {"Racing", "Local Wireless"}, {1, 0}, "0 1",
      {"0|netrace: place 1 back after a restart; the setup again",
       "1|netrace: back in the race, place 1 of 2; the setup next",
       "1|netrace: the setup is not this build's",
       "1|lobby: notice Could not join the race."}, {0}, 0, 0 },

    // Gone again as it loads: the host forgets it, and sends nothing away
    // when netstep gives the place up.
    { "restart_lost_loading", 1000, 2, LANG_EN, 1, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {500, 1, "gone"},
       {600, 1, "boot"}, {700, 1, "gone"}, {750, 1, "holdover"}}, 0,
      {"Racing", NULL}, {1, 0}, "0 1",
      {"0|netrace: place 1 back after a restart; the setup again",
       "1|netrace: back in the race, place 1 of 2; the setup next",
       "1|netrace: setup taken"}, {0}, 0, 0 },

    // ... and restarted again: back in once more, the race held for it
    // still.
    { "restart_twice", 1500, 2, LANG_EN, 1, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {500, 1, "gone"},
       {600, 1, "boot"}, {700, 1, "gone"}, {800, 1, "boot"}}, 0,
      {"Racing", "Racing"}, {1, 1}, "0 1",
      {"0|netrace: place 1 back after a restart; the setup again",
       "0|netrace: place 1 back after a restart; the setup again",
       "0|netrace: place 1 loaded again; go, seed",
       "1|netrace: back in the race, place 1 of 2; the setup next",
       "1|netrace: setup taken",
       "1|netrace: back in the race, place 1 of 2; the setup next",
       "1|netrace: setup taken", "1|netrace: loaded, holding for the host",
       "1|netrace: go, seed"}, {0}, 0, 0 },

    // ... lost again as it catches up, and restarted once more: its link
    // taken back has the race's patience, and netrace's again from the
    // answer.
    { "restart_lost_catching_up", 1700, 2, LANG_EN, 1, 3, 0, 3, {120, 260},
      TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {500, 1, "gone"},
       {600, 1, "boot"}, {880, 1, "gone"}, {950, 1, "boot"}}, 0,
      {"Racing", "Racing"}, {1, 1}, "0 1",
      {"0|netrace: place 1 back after a restart; the setup again",
       "0|netrace: place 1 loaded again; go, seed",
       "0|netrace: place 1 back after a restart; the setup again",
       "0|netrace: place 1 loaded again; go, seed",
       "0|netrace: place 1 in step; its link's own patience",
       "1|netrace: go, seed"}, {0}, 0, 0 },

    // The host gone between its answer and the setup.
    { "restart_host_lost", 800, 2, LANG_EN, 1, 3, 0, 3, {120, 260}, TWO,
      {{30, 1, "car"}, {40, 0, "car"}, {80, 0, "start"}, {500, 1, "gone"},
       {600, 1, "boot"}, {615, 0, "gone"}}, 0,
      {NULL, "Local Wireless"}, {0, 0}, "0 1",
      {"0|netrace: place 1 back after a restart; the setup again",
       "1|netrace: back in the race, place 1 of 2; the setup next",
       "1|netrace: place 0 (hp2host) is gone",
       "1|netrace: the host is gone before the setup came"},
      {0}, 0, 30 },
};
#define NUM_SCENARIOS ((int)(sizeof kScenarios / sizeof kScenarios[0]))

// -------------------------------------------------------------- consoles

typedef struct {
    WlMsg m;
    int   at;      // the frame it can be read
} Packet;

typedef struct {
    Packet q[PIPE_MAX];
    int    head, tail;
    int    lastAt;
} Pipe;

typedef struct {
    // Its turn's globals.
    RaceParameters   rp;
    RaceSeats        seats;
    FrontendPlayerInfo fredSeats[RACE_MAX_PLAYERS - 2];
    DriverInfo       table[RACE_PARAMETERS_MAX_DRIVERS];
    RaceEvent        ev;
    FrontendDatabase fred;
    uint32_t         seed;
    RideInfo         rides[RACE_MAX_PLAYERS];
    // Its own.
    NetRace          nr;
    BGameFlow        gf;
    LobbyRace        race;
    int              gone, off;
    uint32_t         patience;
    int              loadingAt, loadedAt, heldAt, racingAt;   // -1 not yet
    int              endedAt;          // the race's last end, -1 not yet
    int              ends;             // the race's ends
    int              frontAt;          // the frontend after it, -1 not yet
    int              busyUntil;        // netstep_ending until this frame
    int              round;            // races loaded, from 0
    int              backNexts;        // lobby_back_next's
    int32_t          notice;
    char             noticeName[WIRELESS_NAME_MAX];
    int              carIn[MAXC];      // the host's: the CARs read
    int              gos;              // GOs sent it
    int              goRecv;           // GOs it read
    int              loadeds;          // LOADEDs it sent
    int              lobbySent;        // the host's BACK sent it
    int              starts;           // StartRaces
    int              sounds, sound0;
    int              pressed;          // this frame
    int              saidGone[MAXC];
    char             lastWait[600];    // since "Wireless Race" came up
    uint32_t         seedBuilt;        // the host's, StartRace's
    uint32_t         seedTaken;        // a client's, at its load
    uint32_t         seedHeld;         // at its hold
    // As it began.
    tGlobalDisplaySettings display;
    EventTree*       tree;
    uint8_t*         state;
    RideInfo         ride1;
    cPlayerSettings  set1;
    int32_t          laps;
    // At GO.
    RaceParameters   goRp;
    DriverInfo       goTable[RACE_PARAMETERS_MAX_DRIVERS];
    RaceEvent        goEv;
    uint32_t         goSeed;
    int8_t           goDriver[MAXC];
    RaceSeats        goSeats;
    int              goDelay;
    int32_t          goGameType, goPlayers, goAborted;
    char             log[LOG_MAX][300];
    int              numLog;
    // A restart.
    int              booted;           // restarts
    int              kicked;           // sent off the network
    int              resumeWait;       // its lobby's: the host's answer next
    int              resumes;          // answers that took it back
    int              resumeFails;      // lobby_resume_failed's
    int              asked[MAXC];      // the host's: REJOINs read, by place
    int              answered[MAXC];   // the host's: RESUMEs sent, by place
    int              nsRejoin[MAXC];   // the host's netstep: let back in
    int              nsCatchAt[MAXC];  // ... caught up on this frame, or -1
    int              nsFreeAt[MAXC];   // ... let go of on this frame, or -1
    // The host's, by place: its link's own patience, PAT_RACE the race's;
    // netrace's due from the answer that let it back in until netstep
    // lets it go.
    uint32_t         peerPat[MAXC];
    int              patientDue[MAXC];
} Console;

static Console         C[MAXC];
#define PAT_RACE      0xffffffffu  // a link's patience: the race's
#define CATCH_FRAMES  20           // a place back caught up, after its GO
static Pipe            g_pipe[MAXC][MAXC];   // [from][to]
static EventTree       g_trees[MAXC];
static uint8_t         g_states[MAXC][16];
static CharacterInfo   g_chars[MAXC][NUM_CHARS];
static const Scenario* S;
static int             g_cur = -1;
static int             g_frame, g_faults;
static uint32_t        g_lcg;

static void fault(const char* fmt, ...)
{
    va_list ap;
    printf("  FAULT frame %d console %d: ", g_frame, g_cur);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    g_faults++;
}

// The harness's own randoms, for the delays: not bDefaultSeed.
static uint32_t lcg(void)
{
    g_lcg = g_lcg * 1103515245u + 12345u;
    return g_lcg >> 16;
}

static int alive(int c)
{
    return c >= 0 && c < S->consoles && !C[c].gone && !C[c].off
        && !C[c].kicked;
}

static void enter(int c)
{
    Console* k = &C[c];

    TheRaceParameters = k->rp;
    TheRaceSeats      = k->seats;
    memcpy(FredSeats, k->fredSeats, sizeof FredSeats);
    memcpy(DriverInfoTable, k->table, sizeof DriverInfoTable);
    TheRaceEvent = k->ev;
    Fred         = k->fred;
    bDefaultSeed = k->seed;
    memcpy(g_rides, k->rides, sizeof g_rides);
    netrace_bind(&k->nr);
    g_cur = c;
}

static void leave(void)
{
    Console* k = &C[g_cur];

    k->rp    = TheRaceParameters;
    k->seats = TheRaceSeats;
    memcpy(k->fredSeats, FredSeats, sizeof FredSeats);
    memcpy(k->table, DriverInfoTable, sizeof DriverInfoTable);
    k->ev   = TheRaceEvent;
    k->fred = Fred;
    k->seed = bDefaultSeed;
    memcpy(k->rides, g_rides, sizeof g_rides);
    netrace_bind(NULL);
    g_cur = -1;
}

static void wLog(const char* line)
{
    Console* k = &C[g_cur];
    int      p;

    printf("[%d] %s\n", g_cur, line);
    // A place said gone once, and only when it is, and a client says it
    // only of the host; to one sent off the network, the host is.
    if (sscanf(line, "netrace: place %d (", &p) == 1 && strstr(line, "is gone")) {
        if (p < 0 || p >= S->consoles || (alive(p) && !k->kicked))
            fault("place %d is not gone", p);
        else if (k->saidGone[p]++) fault("place %d said gone again", p);
        if (g_cur != 0 && p != 0) fault("a client on place %d", p);
    }
    // A wait line said once a change, from "Wireless Race" coming up.
    if (!strncmp(line, "netrace: wait ", 14)) {
        if (!strcmp(line + 14, k->lastWait)) fault("the same wait again");
        snprintf(k->lastWait, sizeof k->lastWait, "%s", line + 14);
    }
    if (k->numLog < LOG_MAX) {
        snprintf(k->log[k->numLog], sizeof k->log[0], "%s", line);
        k->numLog++;
    }
}

static const char* text(int32_t id)
{
    const char* s = portlang_get(S->language, id, NULL);
    return s ? s : "";
}

// -------------------------------------------------------- lobby.c's four

void lobby_latin1(char* out, size_t cap, const char* utf8)
{
    const unsigned char* s = (const unsigned char*)(utf8 ? utf8 : "");
    size_t               o = 0;

    while (*s && o + 1 < cap) {
        unsigned c = *s++;
        if (c >= 0xc0 && c < 0xe0 && (*s & 0xc0) == 0x80)
            c = ((c & 0x1f) << 6) | (*s++ & 0x3f);
        else if (c >= 0x80)
            c = '?';
        if (c == '@' || c > 0xff) c = '?';
        out[o++] = (char)c;
    }
    out[o] = 0;
}

void lobby_back_next(void)
{
    printf("[%d] lobby back next\n", g_cur);
    C[g_cur].backNexts++;
}

void lobby_notice_next(int32_t id, const char* name)
{
    Console* k = &C[g_cur];

    printf("[%d] notice next %ld %s\n", g_cur, (long)id, name);
    if (k->notice) fault("a second notice");
    k->notice = id;
    snprintf(k->noticeName, sizeof k->noticeName, "%s", name ? name : "");
}

static void fillName(char* out, size_t cap, const char* tmpl,
                     const char* name);

// A race taken back from the lobby that would not load: the lobby, up still,
// says so and takes the link down. Once, and only after a restart, netrace
// off.
void lobby_resume_failed(BGameFlow* gf, int32_t id, const char* name)
{
    Console* k = &C[g_cur];
    char     line[300];

    (void)gf;
    printf("[%d] resume failed %ld %s\n", g_cur, (long)id, name);
    if (!k->resumes) fault("a resume failed with none taken");
    if (k->resumeFails++) fault("a resume failed again");
    if (netrace_stage() != NR_OFF)
        fault("a resume failed at stage %d", (int)netrace_stage());
    if (strcmp(k->gf.screen ? k->gf.screen->name : "-", LOBBY_SCREEN_NAME))
        fault("a resume failed off the lobby");
    k->off = 1;
    fillName(line + 14, sizeof line - 14, text(id), name ? name : "");
    memcpy(line, "lobby: notice ", 14);
    wLog(line);
}

// `tmpl` with "$NAME" put in.
static void fillName(char* out, size_t cap, const char* tmpl,
                     const char* name)
{
    const char* at = strstr(tmpl, "$NAME");
    if (!at) snprintf(out, cap, "%s", tmpl);
    else snprintf(out, cap, "%.*s%s%s", (int)(at - tmpl), tmpl, name, at + 5);
}

// ---------------------------------------------------------------- the link

// The host's peer for place p: the places the other way round.
static int peerOf(int place)
{
    return S->consoles - 1 - place;
}

// The console the current one's peer `i` is, or -1.
static int target(int i)
{
    if (g_cur == 0) {
        int p = S->consoles - 1 - i;
        return i >= 0 && p >= 1 && p < S->consoles ? p : -1;
    }
    return i == 0 ? 0 : -1;
}

static WirelessState fState(void)
{
    if (C[g_cur].off) return WIRELESS_OFF;
    if (g_cur == 0) return WIRELESS_HOSTING;
    return alive(0) && !C[g_cur].kicked ? WIRELESS_CONNECTED : WIRELESS_LOST;
}

static int fPeerAlive(int i)
{
    int t = target(i);
    if (t < 0) fault("peerAlive(%d), no such peer", i);
    return !C[g_cur].off && !C[g_cur].kicked && alive(t);
}

static const char* fPeerName(int i)
{
    int t = target(i);
    if (t < 0) fault("peerName(%d), no such peer", i);
    return t >= 0 ? S->names[t] : "";
}

static void sentGo(int t)
{
    int p;

    if (g_cur != 0) fault("a GO from a client");
    if (C[0].heldAt < 0) fault("GO before the host's own load");
    for (p = 1; p < S->consoles; p++)
        if (C[0].nr.driver[p] >= 0 && alive(p) && C[p].heldAt < 0)
            fault("GO to %d before place %d loaded", t, p);
    if (++C[t].gos > 1) fault("GO %d to %d", C[t].gos, t);
}

// The host's answer to a console back after a restart: only to a REJOIN of
// its, once each; one byte (refused) past the event's first race, when the
// host is not racing, or when netstep will not have it back; else the
// consoles, its place and Start's mode.
static void sentResume(int t, const uint8_t* d, size_t n)
{
    Console* h = &C[0];
    int      racing = h->racingAt >= 0 && h->endedAt < h->racingAt;

    if (g_cur != 0) {
        fault("a RESUME from a client");
        return;
    }
    if (h->answered[t]++ >= h->asked[t]) fault("a RESUME to %d unasked", t);
    if (h->round > 0 || !racing || S->noRejoin) {
        if (n != 1) fault("a RESUME of %u bytes to %d, refused", (unsigned)n, t);
        return;
    }
    if (n != 4 || d[0] != S->consoles || d[1] != t
        || d[2] != (uint8_t)h->race.gameType
        || d[3] != (uint8_t)h->race.copsOn)
        fault("a RESUME to %d of %u bytes: %d %d %d %d", t, (unsigned)n,
              n > 0 ? d[0] : -1, n > 1 ? d[1] : -1, n > 2 ? d[2] : -1,
              n > 3 ? d[3] : -1);
}

// netstep_ending's: the last race's end still on the link.
static int fBusy(void)
{
    return g_frame < C[g_cur].busyUntil;
}

static int fSend(int i, uint8_t type, const void* data, size_t n)
{
    int    t = target(i);
    Pipe*  p;
    Packet* k;

    printf("[%d] send %d %02x %u\n", g_cur, i, (unsigned)type, (unsigned)n);
    if (type >= NETRACE_MSG_CAR && type <= NETRACE_MSG_GO && fBusy())
        fault("message %02x with the last race's end on the link",
              (unsigned)type);
    if (n > WL_MSG_MAX) {
        fault("a message of %u bytes", (unsigned)n);
        return 0;
    }
    if (t < 0) {
        fault("send to peer %d, no console", i);
        return 0;
    }
    if (C[g_cur].off) fault("send with the link down");
    if (type == NETRACE_MSG_GO) sentGo(t);
    if (type == LOBBY_MSG_REJOIN && (g_cur == 0 || !C[g_cur].booted))
        fault("a REJOIN from console %d, not restarted", g_cur);
    if (type == LOBBY_MSG_RESUME) sentResume(t, (const uint8_t*)data, n);
    if (type == NETRACE_MSG_LOADED
        && ++C[g_cur].loadeds > C[g_cur].round + 1)
        fault("LOADED %d times in %d races", C[g_cur].loadeds,
              C[g_cur].round + 1);
    if (type == NETRACE_MSG_SETUP && g_cur != 0) fault("a SETUP from a client");
    if ((type == NETRACE_MSG_CAR || type == NETRACE_MSG_UNCAR
         || type == NETRACE_MSG_LOADED) && g_cur == 0)
        fault("a client's message from the host");
    if (!alive(t) || C[g_cur].kicked) return 1;   // lost on the way
    p = &g_pipe[g_cur][t];
    if (p->tail >= PIPE_MAX && p->head > 0) {   // the read ones let go
        memmove(p->q, p->q + p->head,
                (size_t)(p->tail - p->head) * sizeof p->q[0]);
        p->tail -= p->head;
        p->head = 0;
    }
    if (p->tail >= PIPE_MAX) {
        fault("pipe %d to %d full", g_cur, t);
        return 0;
    }
    k = &p->q[p->tail++];
    memset(k, 0, sizeof *k);
    k->m.type = type;
    k->m.len  = (uint8_t)n;
    memcpy(k->m.data, data, n);
    if ((S->corrupt == 1 || (S->corrupt == 2 && C[0].racingAt >= 0))
        && type == NETRACE_MSG_SETUP && n > 6
        && k->m.data[0] == 0 && k->m.data[1] == 0)
        k->m.data[4 + 2] ^= 0x40;   // the header's version
    k->at = g_frame + 1 + (int)(lcg() % (uint32_t)S->delay);
    if (type == NETRACE_MSG_SETUP && C[0].racingAt >= 0) k->at += S->slowSetup;
    if (k->at < p->lastAt) k->at = p->lastAt;
    p->lastAt = k->at;
    // GO to one back after a restart, the host racing: the race's records
    // after it (37d's first message).
    if (type == NETRACE_MSG_GO && C[0].racingAt >= 0) fSend(i, 0x20, "r", 1);
    return 1;
}

static int fRecv(int i, WlMsg* out)
{
    int   t = target(i);
    Pipe* p;

    if (t < 0) {
        fault("recv from peer %d, no console", i);
        return 0;
    }
    if (C[g_cur].off) return 0;
    if (fBusy()) fault("read with the last race's end on the link");
    p = &g_pipe[t][g_cur];
    if (p->head == p->tail || p->q[p->head].at > g_frame) return 0;
    *out = p->q[p->head++].m;
    printf("[%d] recv %d %02x %u\n", g_cur, i, (unsigned)out->type,
           (unsigned)out->len);
    if (g_cur == 0 && out->type == LOBBY_MSG_REJOIN) C[0].asked[t]++;
    if (g_cur == 0 && out->type == NETRACE_MSG_CAR) C[0].carIn[t] = 1;
    if (g_cur == 0 && out->type == NETRACE_MSG_UNCAR) C[0].carIn[t] = 0;
    if (out->type == NETRACE_MSG_GO) C[g_cur].goRecv++;
    return 1;
}

// The next message from peer i, left on the link.
static int fPeek(int i, WlMsg* out)
{
    int   t = target(i);
    Pipe* p;

    if (t < 0) {
        fault("peek at peer %d, no console", i);
        return 0;
    }
    if (C[g_cur].off) return 0;
    if (fBusy()) fault("a peek with the last race's end on the link");
    p = &g_pipe[t][g_cur];
    if (p->head == p->tail || p->q[p->head].at > g_frame) return 0;
    *out = p->q[p->head].m;
    return 1;
}

static void fSetPatience(uint32_t ms)
{
    int q;

    printf("[%d] patience %lu\n", g_cur, (unsigned long)ms);
    C[g_cur].patience = ms;
    for (q = 0; q < MAXC; q++) C[g_cur].peerPat[q] = PAT_RACE;
}

// One link's own: the host's alone, netrace's for a place netstep has let back
// in, the link's own given back once it has caught up.
static void fSetPeerPatience(int i, uint32_t ms)
{
    int t = target(i);

    printf("[%d] patience of peer %d %lu\n", g_cur, i, (unsigned long)ms);
    if (g_cur != 0 || t <= 0) {
        fault("patience of peer %d", i);
        return;
    }
    if (ms == NETRACE_PATIENCE_MS) {
        if (!C[0].patientDue[t]) fault("place %d patient, not let back in", t);
    } else if (ms == 0) {
        if (C[0].nsRejoin[t])
            fault("place %d's patience given back as it catches up", t);
        if (C[0].peerPat[t] != NETRACE_PATIENCE_MS)
            fault("place %d's patience given back, not given", t);
    } else {
        fault("place %d's patience %lu", t, (unsigned long)ms);
    }
    C[0].peerPat[t] = ms;
}

// The host's netstep: a place racing that restarted let back in while the race
// is on, unless the scenario says netstep will not have it; the places let in,
// until their race starts; and one sent off the network, given up on before
// its GO.
static int fRejoin(int p)
{
    printf("[%d] rejoin %d\n", g_cur, p);
    if (g_cur != 0) fault("a client's rejoin");
    if (p <= 0 || p >= S->consoles) {
        fault("rejoin of place %d", p);
        return 0;
    }
    if (C[0].nr.driver[p] < 0) fault("rejoin of place %d, not racing", p);
    if (!C[p].booted) fault("rejoin of place %d, not restarted", p);
    if (C[0].nr.stage != NR_RACING || S->noRejoin) return 0;
    C[0].nsRejoin[p]   = 1;
    C[0].nsCatchAt[p]  = C[0].nsFreeAt[p] = -1;
    C[0].patientDue[p] = 1;
    return 1;
}

static uint8_t fRejoining(void)
{
    uint8_t mask = 0;
    int     p;

    if (g_cur != 0) fault("a client's rejoining");
    for (p = 0; p < MAXC; p++)
        if (C[0].nsRejoin[p]) mask |= (uint8_t)(1u << p);
    return mask;
}

static void fDrop(int i)
{
    int t = target(i), q;

    printf("[%d] drop %d\n", g_cur, i);
    if (g_cur != 0 || t < 0) {
        fault("drop of peer %d", i);
        return;
    }
    if (!alive(t)) fault("place %d sent away, gone already", t);
    if (C[0].nsRejoin[t]) fault("place %d sent away, netstep's still", t);
    if (C[t].gos) fault("place %d sent away after its GO", t);
    if (!C[t].booted) fault("place %d sent away, not restarted", t);
    C[t].kicked        = 1;
    C[0].peerPat[t]    = PAT_RACE;
    C[0].patientDue[t] = 0;
    for (q = 0; q < MAXC; q++) {
        g_pipe[t][q].head = g_pipe[t][q].tail;
        g_pipe[q][t].head = g_pipe[q][t].tail;
    }
}

// The trip to a client and back: longer the later its place.
static int fPeerRtt(int i)
{
    return 10 + 7 * target(i);
}

// netstep's delay for the longest trip: a number of its own for each trip and
// count of places, so that each shows in GO.
int netstep_delay_for(int32_t tripMs, int places)
{
    int p, n = 1, longest = -1;

    if (g_cur != 0) fault("a client asks for the delay");
    for (p = 1; p < S->consoles; p++) {
        if (C[0].nr.driver[p] < 0 || !alive(p)) continue;
        n++;
        longest = 10 + 7 * p;
    }
    if (tripMs != longest || places != n)
        fault("the delay for %ld ms and %d places, not %d and %d",
              (long)tripMs, places, longest, n);
    return 3 + (longest + n) % 6;
}

static const NetRaceNet kNet = {
    fState, fPeerAlive, fPeerName, fSend, fRecv, fSetPatience, fBusy,
    fPeek, fRejoin, fRejoining, fDrop, fSetPeerPatience, fPeerRtt,
};

// The race's own messages: 37d's first (0x20, 0x21) and the end's (the
// host's last frames 0x17, a client's stop 0x16).
static int raceMsg(uint8_t type)
{
    return type == 0x16 || type == 0x17 || type == 0x20 || type == 0x21;
}

// netstep's end, every fourth frame while busy: the host's last frames to
// each client racing, and the clients' messages of the race read as they
// come (up to the first that is not, the lobby's or netrace's); a
// client's stop to the host, and nothing read.
static void fakeDrain(void)
{
    Console* k = &C[g_cur];
    int      p;

    if (!fBusy() || g_frame % 4 != 0) return;
    if (g_cur == 0) {
        for (p = 1; p < S->consoles; p++) {
            Pipe* q = &g_pipe[p][0];

            if (k->nr.driver[p] < 0 || !alive(p)) continue;
            fSend(peerOf(p), 0x17, "f", 1);
            while (q->head != q->tail && q->q[q->head].at <= g_frame
                   && raceMsg(q->q[q->head].m.type))
                q->head++;
        }
    } else if (alive(0)) {
        fSend(0, 0x16, "s", 1);
    }
}

// netstep's word to a console on the link again but not in the race (one
// restarted, in its lobby): the host's frames every eighth frame while it
// races, until netstep lets it back in. Its lobby drops them.
static void fakeServe(void)
{
    const Console* h = &C[0];
    int            p;

    if (g_cur != 0 || h->racingAt < 0 || h->endedAt > h->racingAt
        || g_frame % 8 != 0)
        return;
    for (p = 1; p < S->consoles; p++)
        if (C[p].booted && alive(p) && !h->nsRejoin[p] && !h->nr.resuming[p]
            && !C[p].gos)
            fSend(peerOf(p), 0x17, "f", 1);
}

// ---------------------------------------------------------------- the game

static uint32_t draw(void)
{
    bDefaultSeed = bDefaultSeed * 1664525u + 1013904223u;
    return bDefaultSeed >> 8;
}

static void gStartLoading(void)
{
    Console* k = &C[g_cur];

    printf("[%d] start loading\n", g_cur);
    if (k->loadingAt >= 0) fault("a second load");
    k->loadingAt = g_frame;
    if (!k->round) k->seedTaken = bDefaultSeed;
    bgf_change_to_screen(&k->gf, "Loading", 0);
}

// FrontendDatabase::StartRace, as far as netrace.c cares.
static void gStartRace(void)
{
    RaceParameters* rp = &TheRaceParameters;
    int             i, n = 0;

    printf("[%d] start race\n", g_cur);
    C[g_cur].starts++;
    draw();
    for (i = 0; i < Fred.NumPlayerCars; i++, n++) {
        DriverInfo* d = &DriverInfoTable[n];
        memset(d, 0, sizeof *d);
        d->UniqueDriverNumber = (int8_t)i;
        d->CharacterNumber    = (int8_t)i;
        d->TheDriverType      = 1;
        d->CurrentRideInfo    = g_rides[i];
        d->CurrentRideInfo.CanBeVertexDamaged = 1;
        d->StartingPosition   = *race_player_start(i);
        d->pCharacterInfo     = &g_chars[g_cur][i];
        *race_player_settings(i) = fred_player(&Fred, i)->mPlayerSettings;
    }
    for (i = 0; i < rp->NumAICars && n < RACE_PARAMETERS_MAX_DRIVERS;
         i++, n++) {
        DriverInfo* d = &DriverInfoTable[n];
        RideInfo    ride;

        memset(d, 0, sizeof *d);
        memset(&ride, 0, sizeof ride);
        ride.Type          = (int32_t)(draw() % 40);
        ride.SkinNumber    = (int8_t)(draw() % 4);
        ride.InstanceIndex = 2;   // drawn: StartRace's own
        d->UniqueDriverNumber = (int8_t)(100 + i);
        d->CharacterNumber    = (int8_t)(8 + i);
        d->SkillLevel         = (int8_t)(draw() % 3);
        d->StartingPosition   = 0;   // placed by performance
        d->TheDriverType      = 2;
        d->CurrentRideInfo    = ride;
        d->pCharacterInfo     = &g_chars[g_cur][8 + i];
    }
    rp->NumDriverInfo         = n;
    rp->pDriverInfoTable      = DriverInfoTable;
    rp->GlobalDisplaySettings = Fred.DisplayOptionsData;
    rp->New780                = (int32_t)draw();
    TheRaceEvent.nInitialPlayers = (int16_t)Fred.NumPlayerCars;
    if (Fred.GameType == 4) {
        TheRaceEvent.pState = TheRaceEvent.aOldState;
        memset(TheRaceEvent.aOldState, 0x11, sizeof TheRaceEvent.aOldState);
        TheRaceEvent.nOpponents = (int16_t)rp->NumAICars;
    }
    C[g_cur].seedBuilt = bDefaultSeed;
    gStartLoading();
    Fred.bRaceWasAborted = 0;
}

static RideInfo* gSelectedRide(int p)
{
    if (p < 0 || p >= RACE_MAX_PLAYERS) fault("selectedRide(%d)", p);
    return &g_rides[p & (RACE_MAX_PLAYERS - 1)];
}

static CharacterInfo* gCharacterInfo(int32_t c)
{
    return c >= 0 && c < NUM_CHARS ? &g_chars[g_cur][c] : NULL;
}

// `tmpl` with "$N" put in, once.
static void fillN(char* out, size_t cap, const char* tmpl, const char* n)
{
    const char* at = strstr(tmpl, "$N");
    if (!at) snprintf(out, cap, "%s", tmpl);
    else snprintf(out, cap, "%.*s%s%s", (int)(at - tmpl), tmpl, n, at + 2);
}

// `tmpl` with each "$NAME" and "$N" put in, in one pass: a "$N" in the
// name stays as it is.
static void fillBack(char* out, size_t cap, const char* tmpl,
                     const char* name, const char* n)
{
    size_t o = 0;

    while (*tmpl && o + 1 < cap) {
        const char* v = NULL;

        if (!strncmp(tmpl, "$NAME", 5)) v = name, tmpl += 5;
        else if (!strncmp(tmpl, "$N", 2)) v = n, tmpl += 2;
        else out[o++] = *tmpl++;
        while (v && *v && o + 1 < cap) out[o++] = *v++;
    }
    out[o] = 0;
}

// 37g: each place's console name as the host has it, Latin-1, on every
// console that races; and the lines over a hold and past it, made of them.
static void checkNames(Console* k)
{
    char    want[WIRELESS_NAME_MAX], names[256], line[256], exp[600];
    char    got[600], clock[16];
    uint8_t mask = 0;
    int     p, n;

    for (p = 0; p < S->consoles; p++) {
        lobby_latin1(want, sizeof want, S->names[p]);
        if (strcmp(netrace_place_name(p), want))
            fault("place %d named \"%s\", not \"%s\"", p,
                  netrace_place_name(p), want);
    }
    if (netrace_place_name(-1)[0] || netrace_place_name(MAXC)[0])
        fault("a name for no place");

    // Every place but the host's lost, 75.5 s left: 1:16.
    names[0] = 0;
    for (p = 1; p < S->consoles; p++) {
        lobby_latin1(want, sizeof want, S->names[p]);
        if (names[0]) strcat(names, ", ");
        strcat(names, want);
        mask |= (uint8_t)(1u << p);
    }
    if (!mask) return;
    fillName(line, sizeof line, text(PORTLANG_LINK_LOST), names);
    snprintf(clock, sizeof clock, "1:16");
    n = snprintf(exp, sizeof exp, "%s@", line);
    fillN(exp + n, sizeof exp - (size_t)n, text(PORTLANG_RECONNECTING), clock);
    netrace_held_text(&k->gf, mask, 75500, got, sizeof got);
    if (strcmp(got, exp)) fault("held text \"%s\", not \"%s\"", got, exp);
    netrace_held_text(&k->gf, mask, 0, got, sizeof got);
    if (!strstr(got, "0:00")) fault("held text at 0 \"%s\"", got);
    netrace_held_text(&k->gf, mask, 1, got, sizeof got);
    if (!strstr(got, "0:01")) fault("held text at 1 ms \"%s\"", got);

    exp[0] = 0;
    for (p = 1; p < S->consoles; p++) {
        lobby_latin1(want, sizeof want, S->names[p]);
        fillName(line, sizeof line, text(PORTLANG_CPU_DRIVES), want);
        if (exp[0]) strcat(exp, "@");
        strcat(exp, line);
    }
    netrace_cpu_text(&k->gf, mask, got, sizeof got);
    if (strcmp(got, exp)) fault("CPU text \"%s\", not \"%s\"", got, exp);

    // Each coming back, 42% of the way, after the CPU's lines and on their
    // own; and this console's own catching up.
    {
        char alone[600];
        int  a = 0;

        n = (int)strlen(exp);
        alone[0] = 0;
        for (p = 1; p < S->consoles; p++) {
            lobby_latin1(want, sizeof want, S->names[p]);
            fillBack(line, sizeof line, text(PORTLANG_COMING_BACK), want,
                     "42");
            n += snprintf(exp + n, sizeof exp - (size_t)n, "@%s", line);
            a += snprintf(alone + a, sizeof alone - (size_t)a, "%s%s",
                          a ? "@" : "", line);
        }
        netrace_back_text(&k->gf, mask, 42, got, sizeof got);
        if (strcmp(got, exp)) fault("back text \"%s\", not \"%s\"", got, exp);
        got[0] = 0;
        netrace_back_text(&k->gf, mask, 42, got, sizeof got);
        if (strcmp(got, alone))
            fault("back text alone \"%s\", not \"%s\"", got, alone);
    }
    got[0] = 0;
    netrace_back_text(&k->gf, 0, 42, got, sizeof got);
    if (got[0]) fault("back text for none \"%s\"", got);
    fillN(exp, sizeof exp, text(PORTLANG_CATCHING_UP), "7");
    netrace_catch_up_text(&k->gf, 7, got, sizeof got);
    if (strcmp(got, exp)) fault("catch-up text \"%s\", not \"%s\"", got, exp);
}

static void gGoRacing(void)
{
    Console* k = &C[g_cur];
    int      p;

    printf("[%d] racing\n", g_cur);
    if (k->racingAt >= 0) fault("racing twice");
    if (k->loadedAt < 0) fault("racing before the load");
    if (netrace_stage() != (OFFLINE ? NR_OFF : NR_RACING))
        fault("racing at stage %d", (int)netrace_stage());
    if (k->patience != (OFFLINE ? 0u : NETRACE_PATIENCE_MS))
        fault("racing with patience %lu", (unsigned long)k->patience);
    // The host's GO is on its seed as it is then, and a client that lost
    // the host races on its own as it held.
    if ((g_cur == 0 || !k->goRecv) && bDefaultSeed != k->seedHeld)
        fault("racing on %08lx, held on %08lx", (unsigned long)bDefaultSeed,
              (unsigned long)k->seedHeld);
    k->racingAt = g_frame;
    k->goRp     = TheRaceParameters;
    memcpy(k->goTable, DriverInfoTable, sizeof DriverInfoTable);
    k->goEv        = TheRaceEvent;
    k->goSeed      = bDefaultSeed;
    k->goSeats     = TheRaceSeats;
    k->goDelay     = netrace_delay();
    for (p = 0; p < MAXC; p++) k->goDriver[p] = (int8_t)netrace_driver(p);
    k->goGameType  = Fred.GameType;
    k->goPlayers   = Fred.NumPlayerCars;
    k->goAborted   = Fred.bRaceWasAborted;
    if (!OFFLINE) checkNames(k);
    // Back after a restart: from its lobby, which the race comes back to,
    // and netstep has its pads from here; else from the screens over it.
    {
        int top = k->gf.stack.index > 0
               && !strcmp(k->gf.stack.names[k->gf.stack.index - 1],
                          LOBBY_SCREEN_NAME);

        if (k->resumes && !top)
            fault("back in the race with no lobby to come back to");
        if (!k->resumes && top) fault("the lobby over the race's screens");
        if (k->resumes) C[0].nsCatchAt[g_cur] = g_frame + CATCH_FRAMES;
    }
    if (netrace_back_in() != (k->resumes && !k->round))
        fault("back in %d at GO, in race %d", netrace_back_in(),
              k->round + 1);
    bgf_change_to_screen(&k->gf, "Racing", 0);
    // 37d's first message to each console racing, and each client's to the
    // host, which netrace must leave to the race.
    if (g_cur == 0) {
        for (p = 1; p < S->consoles; p++)
            if (k->goDriver[p] >= 0 && alive(p))
                fSend(peerOf(p), 0x20, "r", 1);
    } else if (alive(0)) {
        fSend(0, 0x21, "r", 1);
    }
}

static const NetRaceGame kGame = {
    gStartRace, gSelectedRide, gCharacterInfo, gStartLoading, gGoRacing,
};

// ---------------------------------------------------------------- the flow

static void wTrace(void* user, const char* line)
{
    (void)user;
    printf("[%d] %s\n", g_cur, line);
}

static void wSound(void* user, int ev)
{
    (void)user;
    printf("[%d] sound %d\n", g_cur, ev);
    if (C[g_cur].sounds++ == 0) C[g_cur].sound0 = ev;
}

static void otherScreen(BGameFlow* gf, BScreenMessage msg,
                        BScreenCallbackData* data)
{
    (void)gf;
    (void)msg;
    (void)data;
}

// The lobby, as far as the race sees it: coming back takes the link down,
// after the line it was left.
static void lobbyScreen(BGameFlow* gf, BScreenMessage msg,
                        BScreenCallbackData* data)
{
    Console* k = &C[g_cur];
    char     line[300];

    (void)gf;
    (void)data;
    if (msg != BMSG_SCREEN_ACTIVATE) return;
    k->off = 1;
    wLog("lobby: link down");
    if (k->notice) {
        if (k->patience != 0)
            fault("back to the lobby with patience %lu",
                  (unsigned long)k->patience);
        fillName(line + 14, sizeof line - 14, text(k->notice), k->noticeName);
        memcpy(line, "lobby: notice ", 14);
        wLog(line);
        k->notice = 0;
    }
}

// netrace's own, with the wait lines said from its coming up.
static void netraceScreen(BGameFlow* gf, BScreenMessage msg,
                          BScreenCallbackData* data)
{
    if (msg == BMSG_SCREEN_ACTIVATE) C[g_cur].lastWait[0] = 0;
    netrace_callback(gf, msg, data);
}

static const BScreenConfig kScreens[] = {
    { "Prev",              0x11111111u, otherScreen },
    { LOBBY_SCREEN_NAME,   0,           lobbyScreen },
    { "Select Car",        0x22222222u, otherScreen },
    { "Select Track",      0x33333333u, otherScreen },
    { NETRACE_SCREEN_NAME, 0,           netraceScreen },
    { "Loading",           0x44444444u, otherScreen },
    { "Racing",            0x55555555u, otherScreen },
};

static const BGameFlowStateInfo kStates[BGF_NUM_STATES] = {
    { "NONE",                     NULL, NULL, NULL },
    { "LOADING_FRONTEND",         NULL, NULL, NULL },
    { "UNLOADING_FRONTEND",       NULL, NULL, NULL },
    { "IN_FRONTEND",              NULL, NULL, NULL },
    { "LOADING_TRACK_COMMON",     NULL, NULL, NULL },
    { "LOADING_TRACK_SPECIFIC",   NULL, NULL, NULL },
    { "RACING",                   NULL, NULL, NULL },
    { "UNLOADING_TRACK_SPECIFIC", NULL, NULL, NULL },
    { "UNLOADING_TRACK_COMMON",   NULL, NULL, NULL },
};

static const char* screenName(const Console* k)
{
    return k->gf.screen ? k->gf.screen->name : "-";
}

// ------------------------------------------------------------- the checks

static const BPopup* upPopup(const Console* k, int* count)
{
    const BPopup* p = NULL;
    int           i;

    *count = 0;
    for (i = 0; i < BPOPUP_COUNT; i++) {
        if (!k->gf.popups[i].active) continue;
        (*count)++;
        p = &k->gf.popups[i];
    }
    return p;
}

static void wantLine(char* want, size_t cap)
{
    char name[WIRELESS_NAME_MAX];
    int  p;

    if (g_cur != 0) {
        lobby_latin1(name, sizeof name, S->names[0]);
        fillName(want, cap, text(PORTLANG_WAITING_FOR_HOST), name);
        return;
    }
    snprintf(want, cap, "%s", text(PORTLANG_WAITING_FOR_CARS));
    for (p = 1; p < S->consoles; p++) {
        if (!alive(p) || C[0].carIn[p]) continue;
        lobby_latin1(name, sizeof name, S->names[p]);
        strncat(want, "@", cap - strlen(want) - 1);
        strncat(want, name, cap - strlen(want) - 1);
    }
}

static void checkFrame(void)
{
    Console*      k = &C[g_cur];
    int           n;
    const BPopup* p  = upPopup(k, &n);
    NetRaceStage  st = netrace_stage();
    int           on = !strcmp(screenName(k), NETRACE_SCREEN_NAME);

    if (n > 1) fault("%d popups up", n);
    if (!on && n) fault("a popup up on %s", screenName(k));
    if (on) {
        char want[600];

        if (!p) {
            fault("\"Wireless Race\" with no popup");
        } else {
            const char* msg = p->cfg.message ? p->cfg.message : "";

            if (!p->parentName || strcmp(p->parentName, NETRACE_SCREEN_NAME))
                fault("the popup's parent is %s",
                      p->parentName ? p->parentName : "-");
            if (p->cfg.title != PORTLANG_LOCAL_WIRELESS)
                fault("the popup's title is %ld", (long)p->cfg.title);
            if (p->cfg.screen != BPOPUP_SCREEN_MEMCARD)
                fault("the popup's screen is %d", (int)p->cfg.screen);
            if (p->cfg.joyPort != -1)
                fault("the popup hears port %d alone", (int)p->cfg.joyPort);
            if (p->cfg.numButtons != 0)
                fault("%d buttons", (int)p->cfg.numButtons);
            if (!(p->cfg.flags & BPOPUP_CANCELABLE)) fault("BACK not taken");
            wantLine(want, sizeof want);
            if (strcmp(msg, want)) fault("the popup says \"%s\"", msg);
        }
        if (st != NR_WAIT) fault("\"Wireless Race\" at stage %d", (int)st);
    }
    if (st != NR_OFF && k->patience != NETRACE_PATIENCE_MS)
        fault("stage %d with patience %lu", (int)st,
              (unsigned long)k->patience);
    if (k->sounds && !k->pressed) fault("sound %d with no press", k->sound0);
}

// The press's sounds: B on "Wireless Race" the cancel, A none.
static void press(const char* key)
{
    Console* k  = &C[g_cur];
    int      on = !strcmp(screenName(k), NETRACE_SCREEN_NAME);
    int      ev = !strcmp(key, "A") ? BJOY_MENU_SELECT : BJOY_MENU_BACK;

    k->sounds  = 0;
    k->pressed = 1;
    if (!bpopup_joy(&k->gf, 0, ev, 1) && ev == BJOY_MENU_BACK)
        bgf_back_button(&k->gf, 0);
    if (!on) return;
    if (ev == BJOY_MENU_SELECT && k->sounds)
        fault("A on the wait: sound %d", k->sound0);
    if (ev == BJOY_MENU_BACK && (k->sounds != 1 || k->sound0 != BSND_MENU_CANCEL))
        fault("B on the wait: %d sounds, the first %d", k->sounds,
              k->sounds ? k->sound0 : 0);
    // A puts it straight back, not a frame later.
    if (!strcmp(screenName(k), NETRACE_SCREEN_NAME)
        && netrace_stage() == NR_WAIT) {
        int n;
        upPopup(k, &n);
        if (!n) fault("no popup after %s", key);
    }
}

// A car chosen: this console's, and on, as car select's continue.
static void chooseCar(void)
{
    Console*         k = &C[g_cur];
    cPlayerSettings* s = &Fred.FrontendPlayers[0].mPlayerSettings;

    if (strcmp(screenName(k), "Select Car"))
        fault("a car chosen on %s", screenName(k));
    g_rides[0].Type          = 3 + 5 * g_cur;
    g_rides[0].SkinNumber    = (int8_t)(g_cur % 4);
    g_rides[0].InstanceIndex = 1;
    g_rides[0].HasDash       = 1;
    g_rides[0].CanBeVertexDamaged = 1;
    s->DriveCameraPOVIndex = (int8_t)g_cur;
    s->TransmissionType    = (int8_t)(g_cur & 1);
    if (!netrace_car_chosen(&k->gf))
        bgf_change_to_screen(&k->gf, "Select Track", 1);
}

// The host's start on Select Track, as track select's.
static void hostStart(void)
{
    Console* k = &C[g_cur];

    if (strcmp(screenName(k), "Select Track"))
        fault("a start on %s", screenName(k));
    TheRaceParameters.TrackNumber = 7;
    if (!(netrace_active()
          && (netrace_host_start(&k->gf) || netrace_car_chosen(&k->gf))))
        gStartRace();
}

// ------------------------------------------------------------- a scenario

static void initConsole(int c)
{
    Console*          k = &C[c];
    FrontendDatabase* f = &k->fred;
    int               i;

    memset(k, 0, sizeof *k);
    // What each console had, none of which a client's race may keep.
    memset(&k->rp, 0x20 + c, sizeof k->rp);
    k->rp.TrackNumber      = 1 + c;
    k->rp.NumPlayerCars    = 2;
    k->rp.NumAICars        = c == 0 ? S->numAI : 5;
    k->rp.NumDriverInfo    = 0;
    k->rp.pDriverInfoTable = DriverInfoTable;
    memset(k->table, 0x40 + c, sizeof k->table);
    memset(&k->seats, 0x50 + c, sizeof k->seats);
    memset(k->fredSeats, 0x58 + c, sizeof k->fredSeats);
    memset(&k->ev, 0x60 + c, sizeof k->ev);
    k->ev.pTree  = &g_trees[c];
    k->ev.pState = g_states[c];
    f->GameType      = c == 0 ? S->gameType : 0;
    f->NumPlayerCars = c == 0 ? 2 : 1;
    f->bRaceWasAborted = 1;
    memset(&f->DisplayOptionsData, 0x70 + c, sizeof f->DisplayOptionsData);
    f->DisplayOptionsData.JumpCams = (int8_t)(c & 1);
    f->DisplayOptionsData.ZoneCams = (int8_t)((c >> 1) & 1);
    for (i = 0; i < 2; i++) {
        cPlayerSettings* s = &f->FrontendPlayers[i].mPlayerSettings;
        memset(s, 0x80 + 0x10 * i + c, sizeof *s);
        snprintf(s->PlayerName, sizeof s->PlayerName, "%c%d", "PQ"[i], c);
    }
    k->seed = 0x1000u + 0x111u * (uint32_t)c;
    k->rides[0].Type = 30 + c;
    k->rides[1].Type = 50 + c;
    k->rides[1].SkinNumber = 2;
    k->rides[1].CanBeVertexDamaged = 1;
    for (i = 0; i < NUM_CHARS; i++) g_chars[c][i].CharacterNumber = i;

    k->display = f->DisplayOptionsData;
    k->tree    = k->ev.pTree;
    k->state   = k->ev.pState;
    k->ride1   = k->rides[1];
    k->laps    = k->rp.NumLapsInRace;
    k->set1    = f->FrontendPlayers[1].mPlayerSettings;
    k->loadingAt = k->loadedAt = k->heldAt = k->racingAt = -1;
    for (i = 0; i < MAXC; i++) {
        k->peerPat[i]   = PAT_RACE;
        k->nsCatchAt[i] = k->nsFreeAt[i] = -1;
    }

    // The lobby's Start: on to car select, the lobby under it.
    k->race.consoles = S->consoles;
    k->race.place    = c;
    k->race.cpu      = c == 0 ? S->cpu : 0;
    k->race.gameType = c == 0 ? 2 : 0;
    k->race.copsOn   = c == 0;
    for (i = 0; i < MAXC; i++) k->race.peer[i] = -1;
    if (c == 0) {
        for (i = 1; i < S->consoles; i++) k->race.peer[i] = peerOf(i);
    } else {
        k->race.peer[0] = 0;
    }
    lobby_latin1(k->race.hostName, sizeof k->race.hostName, S->names[0]);
    k->endedAt = -1;
    k->frontAt = -1;
}

// The game from its start to the lobby with the link up: the flow,
// netrace, and the lobby's screen (its ACTIVATE's "link down" not said:
// the first time, it is not yet down).
static void lobbyUp(Console* k)
{
    BGameFlowHooks hooks;
    int            lines = k->numLog;

    memset(&hooks, 0, sizeof hooks);
    hooks.trace = wTrace;
    hooks.sound = wSound;
    bgf_init(&k->gf, kStates, BGF_NUM_STATES, kScreens,
             (int)(sizeof kScreens / sizeof kScreens[0]), NULL, 0, &hooks);
    k->gf.currLanguage = S->language;
    netrace_init(&kNet, &kGame, wLog);
    bgf_change_to_screen(&k->gf, "Prev", 0);
    bgf_change_to_screen(&k->gf, LOBBY_SCREEN_NAME, 1);
    k->off    = 0;
    k->numLog = lines;
}

static void startConsole(int c)
{
    Console* k = &C[c];

    enter(c);
    lobbyUp(k);
    bgf_change_to_screen(&k->gf, "Select Car", 1);
    if (!OFFLINE) netrace_begin(&k->race);
    leave();
}

// A console gone restarted: its game from the start, its log kept and its
// player's settings its save's, the ones it raced with. Its lobby has joined
// the racing host into its place again (wireless's take back) and says so.
static void boot(int c)
{
    static char      log[LOG_MAX][300];
    Console*         k = &C[c];
    int              numLog = k->numLog, booted = k->booted;
    uint8_t          none = 0;
    cPlayerSettings* s;

    printf("[%d] boot\n", c);
    if (c == 0 || !k->gone) fault("console %d restarted, not a client gone", c);
    memcpy(log, k->log, sizeof log);
    initConsole(c);
    memcpy(k->log, log, sizeof log);
    k->numLog = numLog;
    k->booted = booted + 1;
    enter(c);
    s = &Fred.FrontendPlayers[0].mPlayerSettings;
    s->DriveCameraPOVIndex = (int8_t)c;
    s->TransmissionType    = (int8_t)(c & 1);
    lobbyUp(k);
    fSend(0, LOBBY_MSG_REJOIN, &none, 1);
    k->resumeWait = 1;
    leave();
}

// Its lobby, the host's answer awaited: the host's frames dropped, then
// the race taken back (netrace_begin), or the link down.
static void lobbyRead(void)
{
    Console* k = &C[g_cur];
    WlMsg    m;

    while (k->resumeWait && fRecv(0, &m)) {
        LobbyRace race;
        char      line[300];
        int       i;

        if (m.type != LOBBY_MSG_RESUME) {
            if (m.type != 0x17) fault("the lobby read %02x", (unsigned)m.type);
            continue;
        }
        k->resumeWait = 0;
        if (m.len < 4) {
            snprintf(line, sizeof line,
                     "lobby: %s's race would not take this console back",
                     k->race.hostName);
            wLog(line);
            k->off = 1;
            break;
        }
        memset(&race, 0, sizeof race);
        race.consoles = m.data[0];
        race.place    = m.data[1];
        race.gameType = m.data[2];
        race.copsOn   = m.data[3];
        race.resume   = 1;
        for (i = 0; i < MAXC; i++) race.peer[i] = -1;
        race.peer[0] = 0;
        snprintf(race.hostName, sizeof race.hostName, "%s", k->race.hostName);
        if (race.place != g_cur || race.consoles != S->consoles)
            fault("back in place %d of %d", race.place, race.consoles);
        k->resumes++;
        k->race = race;
        netrace_begin(&race);
        if (netrace_stage() != NR_WAIT)
            fault("back in the race at stage %d", (int)netrace_stage());
    }
}

// The race over (netrace_end). Racing, netstep has given the link its own
// timeout back once every console's frames came in; netrace_end puts the
// race's on again for the way back and tells the lobby. At any other
// stage, or a second time, it does nothing. Racing, netstep's end is
// busy on the link from here, the race's first messages read by now.
static void endRace(void)
{
    Console*     k     = &C[g_cur];
    NetRaceStage was   = netrace_stage();
    int          backs = k->backNexts, lines = k->numLog;
    uint32_t     patience;

    if (was == NR_RACING) {
        int t;

        printf("[%d] netstep: the link's own patience\n", g_cur);
        k->patience  = 0;
        k->busyUntil = g_frame + S->busy[g_cur];
        for (t = 0; t < MAXC; t++) {
            Pipe* q = &g_pipe[t][g_cur];
            while (q->head != q->tail
                   && (q->q[q->head].m.type == 0x20
                       || q->q[q->head].m.type == 0x21))
                q->head++;
        }
    }
    patience = k->patience;
    netrace_end();
    if (was != NR_RACING) {
        if (netrace_stage() != was)
            fault("the end at stage %d left stage %d", (int)was,
                  (int)netrace_stage());
        if (k->backNexts != backs) fault("the lobby told at stage %d", (int)was);
        if (k->patience != patience)
            fault("the patience set at stage %d", (int)was);
        if (k->numLog != lines)
            fault("said \"%s\" at stage %d", k->log[lines], (int)was);
        return;
    }
    k->endedAt = g_frame;
    k->ends++;
    if (netrace_stage() != NR_ENDED || !netrace_active())
        fault("stage %d after the end", (int)netrace_stage());
    if (k->backNexts != backs + 1)
        fault("the lobby told %d times", k->backNexts - backs);
    if (k->patience != NETRACE_PATIENCE_MS)
        fault("the end with patience %lu", (unsigned long)k->patience);
}

// The frontend after the race (the flow's state, which netrace reads):
// loading it, or in it already (the load done between two of netrace's
// frames). The host's lobby tells each client it is back (0x18), which
// is the lobby's to read.
static void frontend(BGameFlowState state)
{
    Console* k = &C[g_cur];
    int      p;

    if (netrace_stage() != NR_ENDED)
        fault("the frontend at stage %d", (int)netrace_stage());
    k->frontAt = g_frame;
    k->gf.current = state;
    if (g_cur != 0) return;
    for (p = 1; p < S->consoles; p++)
        if (alive(p) && fSend(peerOf(p), LOBBY_MSG_BACK, "b", 1))
            C[p].lobbySent = 1;
}

// The event's next race, after the end's save: the same next race on
// every console (main.c's fedSetupNextRace; the track the event's next),
// loading, its hold to come.
static void nextRace(void)
{
    Console* k = &C[g_cur];

    if (netrace_stage() != NR_ENDED)
        fault("the next race at stage %d", (int)netrace_stage());
    TheRaceParameters.TrackNumber++;
    k->round++;
    k->loadingAt = k->loadedAt = k->heldAt = k->racingAt = -1;
    k->gos = k->goRecv = 0;
    gStartLoading();
}

static void consoleFrame(int c)
{
    Console* k = &C[c];
    int      e, stalled;

    enter(c);
    k->sounds  = 0;
    k->pressed = 0;
    for (e = 0; e < MAX_EVENTS && S->ev[e].what; e++) {
        const Event* v = &S->ev[e];
        if (v->frame != g_frame || v->console != c) continue;
        printf("[%d] event %s\n", c, v->what);
        if (!strcmp(v->what, "car")) chooseCar();
        else if (!strcmp(v->what, "start")) hostStart();
        else if (!strcmp(v->what, "A") || !strcmp(v->what, "B"))
            press(v->what);
        else if (!strcmp(v->what, "ai0"))
            TheRaceParameters.NumAICars = 3;   // track select's, not the lobby's
        else if (!strcmp(v->what, "end"))
            endRace();
        else if (!strcmp(v->what, "front"))
            frontend(BGF_LOADING_FRONTEND);
        else if (!strcmp(v->what, "infront"))
            frontend(BGF_IN_FRONTEND);
        else if (!strcmp(v->what, "next"))
            nextRace();
    }
    fakeDrain();
    fakeServe();
    if (k->resumeWait) lobbyRead();

    // A loading console's loop stalls but for a frame in STALL.
    stalled = k->loadingAt >= 0 && k->loadedAt < 0 && g_frame % STALL != 0;
    if (netrace_active() && !stalled) netrace_frame(&k->gf);

    if (k->loadingAt >= 0 && k->loadedAt < 0
        && g_frame - k->loadingAt >= S->load[c]) {
        int i;

        k->loadedAt = g_frame;
        // The load's own randoms, a different count on each console.
        for (i = 0; i <= c; i++) draw();
        k->seedHeld = bDefaultSeed;
        printf("[%d] loaded\n", c);
        if (netrace_hold()) {
            if (k->heldAt < 0 && netrace_stage() >= NR_HOLD)
                k->heldAt = g_frame;
        } else {
            gGoRacing();
        }
    }
    bgf_frame(&k->gf, SIXTIETH);
    checkFrame();
    leave();
}

static int parseDrivers(const char* s, int* out)
{
    int n = 0;
    while (s && *s && n < MAXC) {
        char* end;
        long  v = strtol(s, &end, 10);
        if (end == s) break;
        out[n++] = (int)v;
        s = end;
    }
    return n;
}

static int sameRide(const RideInfo* a, const RideInfo* b)
{
    return a->Type == b->Type && a->InstanceIndex == b->InstanceIndex
        && a->SkinNumber == b->SkinNumber && a->HasDash == b->HasDash
        && a->CanBeVertexDamaged == b->CanBeVertexDamaged;
}

// The car console c chose (chooseCar).
static RideInfo carOf(int c)
{
    RideInfo r;
    memset(&r, 0, sizeof r);
    r.Type          = 3 + 5 * c;
    r.SkinNumber    = (int8_t)(c % 4);
    r.InstanceIndex = 1;
    r.HasDash       = 1;
    r.CanBeVertexDamaged = 1;
    return r;
}

// Each racing place's settings, as console k has them: the ones its
// player had when the car was chosen.
static void checkSettings(const Console* k)
{
    int p;

    for (p = 0; p < S->consoles; p++) {
        if (k->goDriver[p] < 0) continue;
        if (memcmp(&k->nr.cars[p].settings,
                   &C[p].fred.FrontendPlayers[0].mPlayerSettings,
                   sizeof(cPlayerSettings)))
            fault("place %d's settings are not its player's", p);
    }
}

// Player d's settings in console k's race.
static const cPlayerSettings* settingsOf(const Console* k, int d)
{
    return d < 2 ? &k->goRp.PlayerSettings[d] : &k->goSeats.PlayerSettings[d - 2];
}

static void checkHost(void)
{
    const Console* h = &C[0];
    int            want[MAXC], n, p, players = 0;

    g_cur = 0;
    if (memcmp(&h->rides[1], &h->ride1, sizeof h->ride1)
        || memcmp(&h->fred.FrontendPlayers[1].mPlayerSettings, &h->set1,
                  sizeof h->set1))
        fault("the host's second player not put back");
    if (h->racingAt < 0 || !S->drivers) return;
    checkSettings(h);
    n = parseDrivers(S->drivers, want);
    for (p = 0; p < S->consoles; p++) {
        int d = p < n ? want[p] : -1;
        RideInfo car = carOf(p);

        if (h->goDriver[p] != d)
            fault("place %d drives %d, not %d", p, h->goDriver[p], d);
        if (d < 0) continue;
        players++;
        car.CanBeVertexDamaged = h->goPlayers <= 2 || d == 0;
        if (h->goTable[d].UniqueDriverNumber != d
            || !sameRide(&h->goTable[d].CurrentRideInfo, &car))
            fault("player %d: driver %d, type %d damage %d", d,
                  h->goTable[d].UniqueDriverNumber,
                  (int)h->goTable[d].CurrentRideInfo.Type,
                  h->goTable[d].CurrentRideInfo.CanBeVertexDamaged);
        if (memcmp(settingsOf(h, d), &C[p].fred.FrontendPlayers[0].mPlayerSettings,
                   sizeof(cPlayerSettings)))
            fault("player %d's settings are not place %d's", d, p);
    }
    // The AI racers are StartRace's own, drawn, as many as the lobby says,
    // in front; the players behind them in place order.
    if (h->goRp.NumAICars != S->cpu || h->goPlayers != players
        || h->goRp.NumPlayerCars != players
        || h->goRp.NumDriverInfo != players + S->cpu)
        fault("%ld AI racers, %ld players, %ld drivers for %d and %d",
              (long)h->goRp.NumAICars, (long)h->goPlayers,
              (long)h->goRp.NumDriverInfo, S->cpu, players);
    for (p = 0; p < h->goRp.NumDriverInfo; p++) {
        const DriverInfo* t = &h->goTable[p];
        int at = p < players ? S->cpu + 1 + p : 0;
        if (p >= players && (t->CurrentRideInfo.HasDash
                             || t->CurrentRideInfo.InstanceIndex != 2))
            fault("driver %d not in a car StartRace drew", p);
        if (t->StartingPosition != at)
            fault("driver %d starts at %d, not %d", p,
                  t->StartingPosition, at);
    }
    if (h->goRp.NumLapsInRace != (S->gameType == 5
            ? h->goRp.NumAICars + h->goRp.NumPlayerCars - 1 : h->laps))
        fault("%ld laps", (long)h->goRp.NumLapsInRace);
    if (h->goTable[0].CurrentRideInfo.CanBeVertexDamaged != 1)
        fault("the host's car not damageable");
}

static void checkClient(int c)
{
    const Console* h = &C[0];
    const Console* k = &C[c];
    RaceParameters rp;
    RaceEvent      ev;
    int            i;

    g_cur = c;
    if (k->loadingAt >= 0 && k->seedTaken != h->seedBuilt)
        fault("loaded on seed %08lx, the race built on %08lx",
              (unsigned long)k->seedTaken, (unsigned long)h->seedBuilt);
    // Sent off the network as it loaded: racing alone.
    if (k->racingAt < 0 || k->kicked) return;
    // Racing still (the last race's end before its GO, if any).
    if (k->endedAt < k->racingAt) {
        const Pipe* p = &g_pipe[0][c];
        if (alive(0) && (p->head == p->tail || p->q[p->head].m.type != 0x20))
            fault("the race's message not left to the race");
        p = &g_pipe[c][0];
        if (alive(0) && h->racingAt >= 0
            && (p->head == p->tail || p->q[p->head].m.type != 0x21))
            fault("the race's message to the host not left to the race");
    }
    if (h->racingAt < 0) return;
    checkSettings(k);
    if (k->goSeed != h->goSeed)
        fault("seed %08lx at GO, the host's %08lx", (unsigned long)k->goSeed,
              (unsigned long)h->goSeed);
    rp = k->goRp;
    rp.GlobalDisplaySettings = h->goRp.GlobalDisplaySettings;
    if (memcmp(&rp, &h->goRp, sizeof rp)) fault("the parameters differ");
    {
        tGlobalDisplaySettings d = k->display;
        d.JumpCams = h->goRp.GlobalDisplaySettings.JumpCams;
        d.ZoneCams = h->goRp.GlobalDisplaySettings.ZoneCams;
        if (memcmp(&k->goRp.GlobalDisplaySettings, &d, sizeof d))
            fault("the display settings are not its own with the host's "
                  "cameras");
        if (memcmp(&k->fred.DisplayOptionsData, &k->display, sizeof d))
            fault("its own display settings changed");
    }
    for (i = 0; i < h->goRp.NumDriverInfo; i++) {
        DriverInfo a = k->goTable[i], b = h->goTable[i];
        if (a.pCharacterInfo != &g_chars[c][a.CharacterNumber])
            fault("driver %d's character not this console's", i);
        a.pCharacterInfo = b.pCharacterInfo = NULL;
        if (h->goPlayers > 2 && i < h->goPlayers) {
            if (a.CurrentRideInfo.CanBeVertexDamaged != (i == k->goDriver[c]))
                fault("player %d's car dents: %d", i,
                      a.CurrentRideInfo.CanBeVertexDamaged);
            a.CurrentRideInfo.CanBeVertexDamaged =
                b.CurrentRideInfo.CanBeVertexDamaged;
        }
        if (memcmp(&a, &b, sizeof a)) fault("driver %d differs", i);
    }
    ev = k->goEv;
    if (ev.pTree != k->tree) fault("the event's tree not its own");
    if (h->goEv.pState == TheRaceEvent.aOldState) {
        if (ev.pState != TheRaceEvent.aOldState)
            fault("the event's state not in the event");
    } else if (ev.pState != k->state) {
        fault("the event's state not its own");
    }
    ev.pTree  = h->goEv.pTree;
    ev.pState = h->goEv.pState;
    if (memcmp(&ev, &h->goEv, sizeof ev)) fault("the event differs");
    if (memcmp(k->goDriver, h->goDriver, sizeof k->goDriver))
        fault("the drivers differ");
    if (memcmp(&k->goSeats, &h->goSeats, sizeof k->goSeats))
        fault("the seats past the second differ");
    if (k->goRecv && k->goDelay != h->goDelay)
        fault("%d frames of delay, the host's %d", k->goDelay, h->goDelay);
    if (k->goGameType != h->goGameType || k->goPlayers != h->goPlayers)
        fault("game type %ld players %ld, the host's %ld %ld",
              (long)k->goGameType, (long)k->goPlayers, (long)h->goGameType,
              (long)h->goPlayers);
    if (k->goAborted) fault("the race was aborted");
    if (k->starts) fault("a client's own StartRace");
}

// The host's links, each frame: netrace's patience on a place's own from the
// answer that let it back in while netstep has it, and given back within two
// frames of netstep letting it go.
static void checkPatience(void)
{
    const Console* h = &C[0];
    int            p;

    if (C[0].gone) return;
    for (p = 1; p < S->consoles; p++) {
        if (!alive(p) || C[p].kicked) continue;
        if (h->patientDue[p] && h->peerPat[p] != NETRACE_PATIENCE_MS)
            fault("place %d let back in, its link's patience %lu", p,
                  (unsigned long)h->peerPat[p]);
        if (!h->patientDue[p] && h->nsFreeAt[p] >= 0
            && g_frame >= h->nsFreeAt[p] + 2
            && h->peerPat[p] == NETRACE_PATIENCE_MS)
            fault("place %d caught up, its link's patience still the race's",
                  p);
    }
}

static void runScenario(const Scenario* sc)
{
    int c, f, e, at[MAXC];

    S        = sc;
    g_faults = 0;
    g_frame  = 0;
    g_lcg    = 1;
    memset(g_pipe, 0, sizeof g_pipe);
    printf("scenario %s\n", sc->name);
    for (c = 0; c < sc->consoles; c++) initConsole(c);
    for (c = 0; c < sc->consoles; c++) startConsole(c);

    for (f = 0; f < sc->frames; f++) {
        g_frame = f;
        for (e = 0; e < MAX_EVENTS && sc->ev[e].what; e++) {
            const Event* v = &sc->ev[e];
            if (v->frame != f) continue;
            if (!strcmp(v->what, "gone")) {
                int t;
                printf("[%d] gone\n", v->console);
                C[v->console].gone = 1;
                C[0].peerPat[v->console]    = PAT_RACE;
                C[0].patientDue[v->console] = 0;
                for (t = 0; t < MAXC; t++) {
                    g_pipe[v->console][t].head = g_pipe[v->console][t].tail;
                    g_pipe[t][v->console].head = g_pipe[t][v->console].tail;
                }
            } else if (!strcmp(v->what, "off")) {
                C[v->console].off = 1;
            } else if (!strcmp(v->what, "boot")) {
                boot(v->console);
            } else if (!strcmp(v->what, "holdover")) {
                printf("[0] netstep: place %d given up\n", v->console);
                C[0].nsRejoin[v->console]   = 0;
                C[0].nsFreeAt[v->console]   = f;
                C[0].patientDue[v->console] = 0;
            }
        }
        for (c = 1; c < sc->consoles; c++)
            if (C[0].nsCatchAt[c] == f) {
                printf("[0] netstep: place %d caught up\n", c);
                C[0].nsRejoin[c]   = 0;
                C[0].nsCatchAt[c]  = -1;
                C[0].nsFreeAt[c]   = f;
                C[0].patientDue[c] = 0;
            }
        for (c = 0; c < sc->consoles; c++)
            if (!C[c].gone) consoleFrame(c);
        checkPatience();
    }

    for (c = 0; c < sc->consoles; c++) {
        Console* k = &C[c];

        g_cur = c;
        if (sc->endScreen[c] && strcmp(screenName(k), sc->endScreen[c]))
            fault("ends on %s, not %s", screenName(k), sc->endScreen[c]);
        if (!k->gone && (k->racingAt >= 0) != sc->racing[c])
            fault("%s racing", k->racingAt >= 0 ? "ends" : "never");
        if (k->notice) fault("a notice left for the lobby");
        if (k->backNexts != k->ends)
            fault("the lobby told %d times for %d ends", k->backNexts,
                  k->ends);
        if (k->endedAt >= 0 && k->patience != NETRACE_PATIENCE_MS)
            fault("ended with patience %lu", (unsigned long)k->patience);
        if (OFFLINE && k->numLog)
            fault("said \"%s\" with no wireless race", k->log[0]);
        if (k->lobbySent && !k->gone) {
            const Pipe* q = &g_pipe[0][c];
            int         i;

            for (i = q->head; i < q->tail; i++)
                if (q->q[i].m.type == LOBBY_MSG_BACK) break;
            if (i == q->tail) fault("the lobby's BACK read after the end");
        }
        if (!k->gone) {
            NetRaceStage want = k->racingAt >= 0 && !OFFLINE ? NR_RACING
                                                             : NR_OFF;
            int          p;

            // After the last end: the frontend's, the next race's GO, its
            // hold, or still ended.
            if (k->endedAt >= 0 && !OFFLINE) {
                if (k->frontAt > k->endedAt) want = NR_OFF;
                else if (k->racingAt > k->endedAt) want = NR_RACING;
                else if (k->heldAt > k->endedAt) want = NR_HOLD;
                else want = NR_ENDED;
            }

            enter(c);
            if (netrace_stage() != want)
                fault("ends at stage %d, not %d", (int)netrace_stage(),
                      (int)want);
            // Nothing built or taken: no place drives.
            for (p = 0; p < MAXC && k->loadingAt < 0; p++)
                if (netrace_driver(p) != -1)
                    fault("place %d drives %d with no race", p,
                          netrace_driver(p));
            // A load while racing (a restart) is not held, nor one with no
            // wireless race.
            if (want != NR_ENDED && netrace_hold())
                fault("a second load held");
            leave();
        }
    }
    // Each console's lines in its own order.
    memset(at, 0, sizeof at);
    for (e = 0; e < MAX_EXPECT && sc->expect[e]; e++) {
        const char* want = sc->expect[e];
        int         c2   = want[0] - '0';
        size_t      n    = strlen(want + 2);

        g_cur = c2;
        while (at[c2] < C[c2].numLog && strncmp(C[c2].log[at[c2]], want + 2, n))
            at[c2]++;
        if (at[c2] == C[c2].numLog) {
            fault("never said \"%s\" (in order)", want + 2);
            break;
        }
        at[c2]++;
    }
    checkHost();
    for (c = 1; c < sc->consoles; c++) checkClient(c);
    g_cur = -1;
    printf("faults %d\n", g_faults);
}

int main(int argc, char** argv)
{
    int total = 0, a, i;

    if (argc < 2) {
        for (i = 0; i < NUM_SCENARIOS; i++) {
            runScenario(&kScenarios[i]);
            total += g_faults;
        }
    } else {
        for (a = 1; a < argc; a++) {
            int found = 0;
            for (i = 0; i < NUM_SCENARIOS; i++) {
                if (strcmp(kScenarios[i].name, argv[a])) continue;
                runScenario(&kScenarios[i]);
                total += g_faults;
                found = 1;
            }
            if (!found) {
                fprintf(stderr, "unknown scenario: %s\n", argv[a]);
                return 2;
            }
        }
    }
    printf("total faults %d\n", total);
    return 0;
}
