# The Local Wireless lobby (TASKS 37b-2, 63)

The port's own. On retail, Players 2 on a mode screen means split screen
on one PS2, and its car select is "Select Car2P". The port has no split
screen (the user, 2026-10-13). Its multiplayer is local wireless, with
up to eight New 3DS consoles (`docs/formats/wireless.md`). The lobby is
where they find each other before car select.

Since TASKS 63 the way in is the main menu's own row, Local Wireless,
and the host sets the race up after Host, not before. Since TASKS 68 it
is the third row, above Options (`docs/formats/debug-menu.md`, "The
main menu's order"). The user, 2026-10-14: a top-level entry "may be better", and
setting up then picking Local Wireless "can confuse people". It used to
be Players 2 on the Challenge, which also hid that a client's mode is the
host's.

- `debugmenu_patch.c` adds the main menu's row (MENUITEM_4, MI_4_MASK,
  a filler) to FRONTB's chunk, above the hidden debug row, which is the
  fifth now (`docs/formats/debug-menu.md`). `gameflow.c` shows the
  lobby's blurb on its highlight and goes to the lobby, pushed, on its
  select.
- `bsetup.c` shows Players 2 as "Local Wireless" with its own blurb
  while `BSetup.wirelessPlayers` is set, and holds Players there. `main.c`
  sets it only while the host sets the race up (`lobby_on_setup`); at
  any other time the setup hook answers that only pad port 0 is plugged
  in, so Players stays at 1, as on a PS2 with one pad. With Players 2,
  where retail goes on to "Select Car2P", the port goes on to the lobby
  instead. That covers Challenge and the four setups behind its Setup
  (Single Race, Knockout, Lap Knockout, Free Run).
- `lobby.c` is the screen "Local Wireless". It has no `<3ds.h>`: the
  link comes in through `LobbyNet` (`lobby.h`), which `main.c` fills
  with `wireless.c`'s calls. `tools/lobby_check.py` runs it on the
  host.
- `portlang.c` holds the port's strings, which retail never had to say,
  in retail's six languages.

## The screen

"Local Wireless" is a screen with no Flailer hash of its own (hash 0).
It draws nothing but one popup at a time, on the memory card's popup
screen: the buttons side by side under the message, the lobby's name
over it as the title, and BACK the way out. Each step is a new popup.
The previous one is taken down with no sound and no answer.

| State | The message | Buttons | What A does | BACK |
|---|---|---|---|---|
| Ask | "Host a race, or join one?" | Host, Join | Host: asks the mode. Join: searches. | Back to the main menu |
| Mode | "Which mode will you host?" | Hot Pursuit, World Racing | Either: the setup | Ask |
| Hosting | "Waiting for players:", then each name, then "CPU racers: n" where there is a choice | Start, once a client is on; CPU Racers where there is a choice | Start: starts the race. CPU Racers: one more. | Ask |
| Searching | "Looking for races..." | none | Puts it back | Ask |
| Found | "Race: name", "Players: n/max" | Join, Next | Join: joins. Next: the next race found. | Ask |
| Joined | "Waiting for name to start the race." | none | Puts it back | Ask |
| Notice | what went wrong | OK | Ask, or Searching after a failed join | the same as A |

A popup with no buttons gives SELECT an answer that only puts it back,
with no sound. BACK plays the cancel sound. Every other answer plays
the select sound.

Going to Ask takes the link down: UDS's network is left and UDS
stopped. Leaving the screen any way but on to car select takes it down
too, and so does coming back from car select (SCREEN_ACTIVATE starts at
Ask). Only the host's Start and a client's start message go on to
"Select Car" with the link up.

### The host's setup (TASKS 63)

Host, with the console's wireless on, asks the mode. Its buttons are the
main menu's own two, retail's strings: Hot Pursuit (10023) with the cops
on and World Racing (10022) with them off, as the main menu's items set
them. The highlight starts on the one hosted last, Hot Pursuit at first.
BACK goes to Ask.

A mode sets the flow's cops (`gf->copsOn` and the police hook, as the
main menu does), tells `main.c` the setup is on (`lobby_on_setup(1)`),
and goes to retail's Challenge (`LOBBY_SETUP_SCREEN`), pushed over the
lobby. The link is still down. There the host picks the race type and
the rest as retail has them, Players reading Local Wireless, and Setup
leads to the race type's setup as always. The setup's select with
Players 2 goes to the lobby, pushed again.

The lobby, activated with the setup on, tells `main.c` it is over
(`lobby_on_setup(0)`) and looks down the stack for the lobby that went
to the setup:

- found: the select came back. The stack is popped to under that lobby
  (`bgf_pop_until`, then `bgf_pop_screen`), so it reads Prev, then this
  lobby, as if the setup had never been pushed, and hosting begins. B
  from the list, then B again, leave to the main menu.
- not found: BACK from the Challenge popped the old lobby, and this is
  it. The mode is asked again.

The race's mode is then whatever the Challenge left in Fred, which Start
sends on.

### Hosting

Hosting starts UDS and a network of up to 8 consoles. The popup's lines
are "Waiting for players:", this console's name, then each client still
on, in the order they came. It goes up again only when that changes, so
the list stays put while nothing happens. Start shows once one client
is on. A client that goes is dropped from the list. Its place in the
network is cleared too (`wireless_forget_lost`), or it would keep the
next console out.

Start closes the network and sends each client, reliably, the message
`LOBBY_MSG_START` (0x10) with four bytes: how many consoles there are,
the client's place (1 on; the host is 0), the host's Fred.GameType (the
flow's gameType hook) and its cops (TASKS 63). Then it goes on. If the
last client went as Start was pressed, the list comes back instead.

If the network goes from under the host, it says local wireless could
not start, and OK goes back to Ask. If the console's wireless is off,
it says that instead (below).

### CPU racers (TASKS 37c-2)

Retail's grid has eight cars. Where the race setup the lobby came from
has AI racers, the host chooses how many race beside the consoles:
none, or up to eight less the consoles on the network. The user asked
for it on 2026-10-14. Each console already picks its own car and
transmission on its own car select (`docs/formats/netrace.md`).

`main.c` tells the lobby what the setup has (`lobby_cpu_wish`), asked
each time hosting begins: the count the host's starts at, or no choice.

| Fred.GameType | The count starts at |
|---|---|
| 3, Single Race | Opponents "Full Grid": as many as fit. "1": one. "None": none. With the cops on, none. |
| 4, Knockout; 5, Lap Knockout | Two, retail's for two players |
| anything else (Free Run, Be A Cop) | No choice: no line and no button |

The host's list then ends with "CPU racers: n", n the wish but no more
than fit beside the consoles on it, so it falls as consoles join and
rises again as they go. With 8 consoles on there is no room, and no
line. The buttons are:

- no client yet: CPU Racers alone;
- a client on: Start and CPU Racers, the highlight where it was;
- no choice: Start alone once a client is on, as before.

A on CPU Racers counts one more, and none again past as many as fit.
The highlight stays on CPU Racers while the list changes under it, so
an A meant for the count never starts the race. Start takes the count
shown into `LobbyRace.cpu`, which the host's netrace adds to the AI
racers (`docs/formats/netrace.md`, "The build"); a client's is 0.

The lobby says "lobby: cpu n" for each count and "lobby: start, c
consoles, n CPU racers" at Start (where there is no choice, "lobby:
start, c consoles").

### Joining

Join starts UDS and scans at once. While nothing is found, it scans
again every second (`LOBBY_SCAN_MS`), with "Looking for races..." up.
The first scan that finds a race shows the first one found: its host's
name and how many consoles of how many are on it. Next shows the next
race. Past the last, it scans again and starts over at the first, or
goes back to searching when there are none left. After Next, the
highlight stays on Next, so A alone walks the races.

Join joins that race. Then the client waits, reading the link each
frame, until the host's start message comes, and goes on. If the link
goes first, it says "The link to name was lost.", and OK goes back to
Ask. A failed join says so, and OK goes back to searching.

A client comes from the main menu, through no mode screen and no setup,
so its Fred holds nothing of the race. The start's last two bytes are
the host's mode: `LobbyRace.gameType` and `copsOn`, which `main.c` puts
in Fred before car select (GameType, two player cars, the cops, the
cars that mode makes available), so a client's car select offers what
the host's does. A start of two bytes, from a host before TASKS 63,
leaves them -1 and 0, and nothing is put.

### After the race (TASKS 37f)

A wireless race comes back to the lobby with the link up, not to the
main menu. Once the race leaves lockstep (`netstep.md`, "The end"),
`netrace_end` calls `lobby_back_next`, and the frontend comes back on
the lobby. Where it comes back is set at the frontend's unload before
the race: `gameflow.c`'s `bgf_unlaunch_frontend_menus` asks the
`raceReturn` hook first, which names `LOBBY_SCREEN_NAME` while netrace
is on (`main.c`'s `hookRaceReturn`), and pops the stack to it when it is
there, as it is under car select; the relaunch after the race opens the
stack's top. Retail's return by game type is unchanged for every other
race. An event's next race (Next Race, Restart Event: `netrace.md`,
"The next race") loads with no frontend between, and the lobby is next
once the last race's Quit loads the frontend.

On ACTIVATE with that set (`backFromRace`):

- The host, still hosting: its network open again, "Waiting for
  players:" again, and each client still on awaited: sent
  `LOBBY_MSG_BACK` (0x18, one byte), a reliable message. A client is
  listed once its own `LOBBY_MSG_BACK` is read ("name is back"); Start
  shows only once no client still on is awaited. A console that joins
  the open network after the race was never in it, so it is listed at
  once. One gone while awaited goes, and the next in line takes its
  place, its flag with it (`forgetLost`), as the peers' do.
- A client, still on its host's network: sends its `LOBBY_MSG_BACK`,
  waits for the host's next Start ("Waiting for $NAME to start the
  race.", the host's own back read on the way), and goes on with it as
  before.
- Each, once every other console still on is back, or gone, gives the
  link its own timeout again (`LobbyNet.setPatience(0)`, "every
  console back"): the race's end gave it netrace's long one, for each
  console's save, unload and frontend load.
- Everything else read on the way is the race's last (its records, a
  stop said again) and is dropped: none of it reaches the next race.
- With the network gone on the way, or the host lost, the line that
  says so, as before; with the console's wireless off, that line. The
  race's own notice (`lobby_notice_next`) wins over the return: the
  link goes down. The return is never left over for the next time the
  lobby comes up, nor are the awaited flags once the link goes down.

### Back in a race (TASKS 37g-3)

A console switched off or closed mid-race comes back the way it came:
Local Wireless, Join, the host's race found and joined. Each joiner,
once joined, sends `LOBBY_MSG_REJOIN` (0x19, one byte) to the host:

- A host in its lobby lets it be: a joiner is listed as ever. Back from
  a race, a client still awaited that sends REJOIN in place of BACK
  (one that restarted as the race ended, and joined again) is as good
  as back.
- A racing host has let the node on only into the place of a console
  the race holds for, by its name and friend code seed (37g-2,
  `wireless.md`). Its race answers (`netrace.md`, "Back after a
  restart") with `LOBBY_MSG_RESUME` (0x1a): the consoles, the place, and
  Start's game type and cops.

The joiner waits as it does for Start, and RESUME starts its race from
the lobby ("lobby: back in NAME's race, place p of n, game type t, cops
on/off"): `LobbyRace.resume` is 1, and the lobby goes to `LS_RESUMING`,
the wait still up. The race's setup comes next, and the console loads
from here, with no car select: its car is the one in the setup. The
lobby screen's going (the load) keeps the link up, as car select's
does. While it waits, the host lost says "The link to NAME was lost."
("lost NAME as the race came back"), and B goes back to the question.

RESUME of one byte is a race that will not take the console back (an
event's later race, its records not kept, or the hold over): "Could not
join the race.", OK, the question, the link down ("lobby: NAME's race
would not take this console back"). A setup the race cannot take ends
the same way (`lobby_resume_failed`, "the race did not come back").

### Wireless communication off (TASKS 62)

The 3DS can have its wireless communication turned off: from the HOME
Menu on a New 3DS, or the switch on an Old 3DS. The system says so on
the shared page: NETWORK_STATE (0x1FF81067, `OS_SharedConfig->
network_state`) is 7 then (3dbrew, "Configuration Memory"; 2 is
Internet, 3, 4 and 6 local). `wireless_radio_off` reads it. The lobby
asks through `LobbyNet.radioOff`, which `main.c` fills with that, or
with the config's `WirelessOff 1` (below).

- Host or Join with it off says "Wireless communication is turned off.
  Turn it on from the HOME Menu to play over Local Wireless." UDS is
  never started. OK goes back to Ask, so turned on again (the game
  suspended on HOME), Host or Join works.
- The same line wherever local wireless would not start or went with
  it off: UDS failing to start, the network failing or going from under
  the host.
- Turned off with the link up (hosting, searching, a race found,
  joined), the link goes down and the line says why, on the lobby's
  next tick or on a press before it (other than BACK, which goes to Ask
  as always). Nothing more is asked of the link: no start, host,
  setOpen, scan, join or send.
- Back in the lobby from the race's setup with a notice to show (a
  console lost, `lobby_notice_next`), with it off the line is this one:
  this console's wireless went, not the other's.

With it on, a start that fails says "Local wireless could not start.
Please try again." (the line used to ask whether the wireless switch
was on, which a New 3DS does not have). Azahar's NETWORK_STATE is
always 2, so `WirelessOff 1` in `sdmc:/nfshp2_config.txt` makes
the lobby take it as off. It is off by default.

### Names

A name is the console's user name, which UDS carries as UTF-8.
`lobby_latin1` turns it into the font's Latin-1. A character past
0xff, a control character, a bad sequence, or `@` (which breaks the
popup's lines) becomes `?`.

## The strings

`portlang.c` holds 19 strings, each in the six languages retail ships
(English, French, German, Italian, Spanish, Swedish), in retail's
encoding, Latin-1. Their IDs start at 2000000 (`PORTLANG_FIRST`), well
past retail's last (980002). `langtab_get` answers those IDs from
`portlang_get`, so a text object, a blurb or a popup's button takes one
like any of retail's. FE_LONGEST gets the longest of the six and FE_ID
the ID's own number, as retail's tables do. Before a language is
chosen (-1), the lobby takes English.

`$NAME`, `$N` and `$MAX` in a string are filled in by the lobby. `@`
starts a new line in a popup's message, as in retail's strings.

| ID | English |
|---|---|
| 2000000 | Local Wireless |
| 2000001 | Up to eight players, each on their own 3DS. |
| 2000002 | Host |
| 2000003 | Join |
| 2000004 | Host a race, or join one? |
| 2000005 | Looking for races... |
| 2000006 | Race: $NAME@Players: $N/$MAX |
| 2000007 | Next |
| 2000008 | Waiting for players: |
| 2000009 | Waiting for $NAME to start the race. |
| 2000010 | Start |
| 2000011 | The link to $NAME was lost. |
| 2000012 | Local wireless could not start. Please try again. |
| 2000013 | Could not join the race. |
| 2000014 | Waiting for a car from: (netrace's) |
| 2000015 | CPU Racers |
| 2000016 | CPU racers: $N |
| 2000017 | Wireless communication is turned off. Turn it on from the HOME Menu to play over Local Wireless. |
| 2000018 | Which mode will you host? |

The main menu's row reads 2000000 (its text object's LanguageID) and
highlights with 2000001 as its blurb.

### How it looks

The lobby's screen has no Flailer art, so its popups sit on black, the
way retail's memory card popups do on BootAutoload, which has no objects
either. The bottom screen shows "LOCAL WIRELESS" over an empty panel. A
popup with one button (Start, OK) shows it where the first of two would
be, as the popup screen's own layout has it.

## On Azahar

`tools/run_azahar_lobby.ps1 -Consoles N` (2 to 8) runs the lobby between
N copies of Azahar, the soak's portable copies under `%TEMP%\nfshp2_wl`
in a room of their own (`docs/formats/wireless.md`, "On Azahar"), on
port 24873.

- Each card's `sdmc:/NFSHP2` gets a junction to each of the user's data
  folders (`%APPDATA%\Azahar\sdmc\NFSHP2`), except SAVES. SAVES is each
  copy's own folder, with the user's saves copied in, so every copy
  starts from the same profile and none writes another's. The script
  refuses to go on if a data folder is a real folder or SAVES is a
  junction.
- Each copy boots the game with `DebugLog 1` and is driven by its own
  log: language and intro if they come, the title, down past World
  Racing and Options to Local Wireless (each move seen in its bracket's
  line), and A. A step waits for its line among the lines logged since
  the last press, since a line can land up to ~7 s late.
- Copy A presses Host, right to World Racing (or, with `-CopsOn`, stays
  on Hot Pursuit) and A, then A on the Challenge as it comes up, which
  hosts. It waits until its list has every copy, then presses Start.
  The rest press right to Join and A to search, wait for hp2host's race,
  join it, and wait for the start and the host's mode, cops on or off
  as the host chose.
- Where the host's list has a CPU racers line, the host presses right
  to CPU Racers, A until the count is `-Cpu` (2 unless said; -1 leaves
  it), one press at a time with a wait past the log's lag, and left
  back to Start. The race must start with that many.
- It passes when every copy reaches Select Car: the host after "start,
  N consoles", each joiner after "started by hp2host, place p of N".
  Screenshots of each step go to `%TEMP%\nfshp2_lobby`.

Session 97, all passing:

| Consoles | Every copy at Select Car | From the host's lobby | Places told |
|---|---|---|---|
| 2 | 115 s from launch | 13 s | 1 of 2 |
| 4 | 139 s | 16 s | 1 to 3 of 4 |
| 8 | 197 s | 22 s | 1 to 7 of 8 |

With 2, B's first scan found nothing, since A was not hosting yet. Its
second, a second later, found A's race at 1 of 8. With 8, the host's
list grew one name at a time in the order they joined, not their
letters, and each joiner was told the place of its turn. Its nine lines
and Start fit the top screen, and the host held 100% speed.

Session 99, 2 consoles with `-Race -Cpu 2`: the host's list said "CPU
racers: 7" alone and 6 once the client was in; A on CPU Racers counted
0, 1 and 2, and Start went with "2 consoles, 2 CPU racers".

`-WirelessOff` puts `WirelessOff 1` on every card: the host presses
Host, the rest Join, and each must log "lobby: wireless communication
off", go back to the question on OK, and never log "wireless: up".
Session 101, 2 consoles: both passed, the line in three lines under the
title with OK below, and Host and Join again after OK. Without it, 2
consoles still reached Select Car: Azahar's NETWORK_STATE does not read
as off.

Session 103 (TASKS 63), 2 consoles with `-Race`: both took the main
menu's Local Wireless 91 s from launch; the host's mode question, World
Racing, the Challenge (Players reading Local Wireless) and its select
had it hosting 16 s later. B joined, the host counted 2 CPU racers and
started; B logged the host's mode (cops off) and both reached Select
Car, then GO on one seed, 4 racers, every logged frame's parts the same.
With `-CopsOn` the host hosted Hot Pursuit, B logged cops on, and the
race had 4 cops; both passed, every logged frame the same.

Session 106 (TASKS 37f-1), 2 consoles with `-Race -Quit`: the host's
Quit Race from the pause ended the race on both. The host was back
hosting with "1 to come" and B came back a second later; both logged
"every console back", and the host's Start took both to Select Car
again. Two runs, both passed.

`-Restart` and `-NextRace` (37f-2) go on from `-Race`: the host's
pause and Restart, or a Knockout finished on `-Finish`'s lockstep frame
(`WirelessTestFinish` on every card) and the results' Next Race. One at
a time with `-Quit`. Their results are in `netstep.md`, "On Azahar":
Restart passed in Session 107, and Next Race has since.

`-Ping ms`, `-Jitter ms` and `-Loss percent` put `tools/udp_delay.py`
between the clients and the room, so a race runs with an internet's delay.
With it two copies that join at the same moment can be given one node
number by Azahar, and one of them is dropped: more than five need several
tries.

## The check

`tools/lobby_check.py` builds `tools/src/lobby_test.c` with `lobby.c`,
`portlang.c` and the real flow and popups under them (`gameflow.c`,
`bpopup.c`, `memcard.c`, `banim.c`). A fake network stands in for
`wireless.c`. It runs 80 scenarios, each a script of presses and of
what the network does: hosting alone, with one, with seven and with a
full network; clients coming and going; the network going; joining,
Next past every race, a failed join, a lost host, leaving; no wireless;
back from car select; a language not yet chosen; French. Six are the
CPU racers': a full grid's wish; counting through every count and back
to none; the count held to the room as clients join and go, with A
pressed as the last one fills it; no choice; a wish asked again on
hosting again; French. Sixteen are the console's wireless off (TASKS
62), whose network the fake sees go two frames after the shared page
says so: Host and Join with it off, with UDS failing too, in French and
with no language, turned on again; turned off while hosting, searching,
on a race found and joined; on the frame of a press (Join, Next past
the last, Start, BACK); and during the race's setup, back in the lobby
with the race's notice, against the same with it on. Eight are the
host's setup (TASKS 63): Hot Pursuit through the Challenge to hosting
and a start; World Racing, and the highlight on it when asked again; B
on the mode; B on the Challenge; the Challenge's Setup and back, then
its select; the same with a client; the wireless off during the setup;
a start of two bytes from a host before 63. Thirteen are back from the
race (TASKS 37f, the key "RB"): the host's list with one client, two
and a third that joins after the race, the next race started; one never
back; one gone while awaited and its place taken; the network gone or
the wireless off on the way; a joiner's wait and its next race, the
host lost on the way or while awaited; the race's notice winning, and
a race joined again after it with no return left over; the host's B
with a client awaited, then Host again. Nine are a race come back to
after a restart (TASKS 37g-3, the key "RL" the race's take from the
lobby, "F" its failure): a client restarted as the race ended, its
REJOIN as good as its BACK; a joiner taken back into a racing host's
race (something else read first), its load from the lobby, back as
from car select and on to the next race; the same on a console that
hosted before; refused; the host lost as the race comes back; the
setup not taken; B while it waits; the wireless off while it waits; the
race's failure with no race come back, waiting for Start and on car
select. The harness's Challenge and
Single Race Setup are screens of nothing whose select and BACK are
presses. Every host scenario's Host goes through the mode (Hot Pursuit)
and the setup's select in one press.

At every frame and after every press it checks:

- one popup up on the lobby, the lobby's own, and none off it;
- the question never up with the link up;
- the mode never up with the link up, nor on Host with the wireless off,
  and its two buttons Hot Pursuit and World Racing;
- the setup told on exactly while the Challenge or its Setup is up, and
  the link down there;
- the host's list against the network, its CPU racers line (the wish,
  no more than fit), and its buttons: Start exactly when a client is
  on, CPU Racers where there is a choice, the highlight where it was
  left;
- the count Start hands on (`LobbyRace.cpu`), once per Start;
- the joiner's wait naming the host joined;
- each press's sound, and no sound without a press;
- a new search scanning at once, and no scan sooner than a second
  after the last;
- each call on the network only when it makes sense (no host or scan
  while on a network, no join of a host the last scan did not see, no
  send to a client that went; no start, host, setOpen, scan, join or
  send with the wireless off);
- the lobby's link down by the end of a frame with the wireless off;
- on to car select only with the link up and the network closed, each
  client told once its place, the count, the game type and the cops the
  police hook last told, and a joiner only after reading its start;
- under car select only Prev and the lobby on the stack, whatever setup
  screens the host went through;
- the mode Start hands on, on the host (the flow's cops as told) and on
  a joiner (the one it read, or none from a two-byte start);
- back out only with the link down;
- back from the race (37f): the frontend on the lobby by `raceReturn`;
  the host's network open again and each client still on sent one
  `LOBBY_MSG_BACK`, a joiner's one sent to the host; a client listed
  once its own is read, and Start only once every client still on is;
  the race's timeout kept until every other console still on is back,
  then the link's own, given back once; a client gone while awaited,
  its place taken by the next, and one who comes after listed at once;
  no return and no awaited flag left over once the link goes down; a
  client's REJOIN (restarted as the race ended) as good as its BACK;
- back in a race (37g-3): each join's REJOIN, one byte, once and on the
  frame of the join, a host's lobby passing over it; a racing host's
  RESUME starting the race from the lobby with `resume` set, the place
  and mode it said, the host's peer and name, the lobby reading nothing
  more until the race is back from its load; a refusal's line, OK, the
  question and the link down; the race's failure acting only while it
  waits on that race, the link down after;
- no popup put up again just as it was on a frame with no press;
- where each scenario ends, and the lines its log must say, in order.

The last line is `total faults N`, and the check passes at 0.

`--mutate` makes 196 mutations of `lobby.c` and one of `gameflow.c`'s
return (out of tree, in parallel). Of the 197, 191 are caught and 6
are equivalent, named in the script:

- `lb-latin1-two`: a two-byte lead's bit 5 is always clear, so masking
  it again changes nothing.
- `lb-hide-index`: every `hidePopup` is followed by a new popup or by
  leaving the screen, so the index it leaves is never read.
- `lb-ask-hide`: Ask is only reached after a popup was dismissed or the
  screen came up, so there is no popup left for it to hide.
- `lb-awaiting-alive`: a console is awaited only while it is on (the
  return sets the flag from `peerAlive`), and the tick forgets one gone,
  its flag with it, before anything asks.
- `lb-start-awaiting`: Start is not on the list while one is awaited,
  and only the race's return makes one awaited.
- `lb-back-join-alive`: the host's peer goes down only with the link
  LOST (`wireless.c`'s `peer_lost` sets both), so CONNECTED alone says
  the host is on.
