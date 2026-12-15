# Bug: the iPhone app's states when coming back to a kept pairing

Found 2026-12-15, in step 7's check on the devices (PLAN.md, step 7).
Reported by the user.

**State: the phone's states were built again the same day, and a take on
the devices works** (16:06 to 16:09; the user: "everything is perfect").
"The take" below has its numbers and what it did not try. "What was
wrong" and "What was built" say what changed; "Still open" says what is
not known. The first sections are the report as it was written.

## What the user sees

Closing the iPhone app and opening it again, with a kept pairing:

- The camera with the loading mark (spinner) shows, and stays forever: the
  headset's content never comes back. Last seen 15:15:48 (phone log
  `take-20261215-151548.jsonl`): 80 s of spinner, no picture.
- Earlier builds the same afternoon showed other wrong states: the
  spinner, then the pairing code ("Headset found · hold still") although
  the headset still had its alignment; or no spinner the user could see.
  Each was "fixed" by a change to the rules below, and the next try failed
  another way. The user's verdict: the states are not a proper state
  machine.

What the user wants (their words and decisions, 2026-12-15):

- While the phone finds its room again: the camera only, with a loading
  mark.
- No hard-coded timers deciding states.
- If the headset has no alignment: the camera, no spinner, and a banner
  that offers to pair again; the code only when the person asks.

## Evidence

### The stuck spinner (15:15:48)

Phone log, seconds from the start:

```
0.00  restoring               (ARKit started from the kept map, 2.5 MB)
0.05  screen restoring
0.37  tracking limited.initializing, map notAvailable
1.17  hello (no reset)        the headset came back to the kept pairing
1.43  tracking limited.relocalizing, map notAvailable
1.55  link: headset pairing locked, 4 locks, video open
2.03  tracking limited.relocalizing, map extending
3.03  tracking limited.relocalizing, map limited
...   no further tracking change, no "restored", 0 pictures, to 80.6 s
      camera frames: 165 every 5.5 s (30 a second)
```

ARKit stayed `limited.relocalizing` for 80 s: it never found its place in
the kept map. Since the timers were removed (see below), nothing ends
that state, so the spinner stays. The poses stay `s: 1`, so the headset
draws nothing.

The headset, meanwhile (logcat): `the phone is lost; calling it` at
15:15:43 and `video closed`, its pose count frozen at 65301. The headset
may have been taken off around then; not checked.

### ARKit not finding a kept map: three times in seven

| Phone run | Result |
|---|---|
| 14:41:16 | Never found in 10 s (then the 10 s give-up). No tracking log yet |
| 14:45:03 | Found at 1.96 s |
| 14:50:32 | Found at 1.96 s |
| 14:52:45 | Found at 2.24 s |
| 14:53:41 | Not found; the app was in the background most of the run |
| 15:14:50 | Found at 2.91 s |
| 15:15:48 | Never found in 80 s |

Spike 6 found the map in 1.9 s in each of its runs. Why ARKit sometimes
does not is not known. Things not yet ruled out:

- Which map was saved: the app saves `getCurrentWorldMap` every 5 s while
  tracking is normal and the map is `mapped`
  (`LiveSession.reportStatus`, `Tuning.mapSaveInterval`), including
  while the phone is handled or right before it is closed.
- Whether a map saved from a session that itself started from a kept map
  relocalizes as well.
- The camera's frame semantics: the app asks for scene depth (`depth` on in
  Settings); spike 6 did not.
- Whether the phone was moved or the view covered when the app was opened.

### The code shown to a headset that was only taken off (15:00)

Chain, from both logs: the headset came off the head at 14:46:29 (the
test app pauses and draws nothing). A phone run at 14:53:41 spent most of
its time in the background; the 10 s give-up counted that time and made a
new map with a new `w`. At 15:00:23 the headset was worn again, saw the
new `w`, dropped its alignment (correct), and the phone showed the code.

## What was changed this session (all uncommitted)

The rules for coming back, in `LiveSession.swift` (`handOver`,
`reportStatus`, `pairAgain`) and `LiveStatus.swift`:

1. First build: settled 3 s after ARKit says `normal`; a fresh map after
   10 s not found; the code after 15 s without pictures.
2. The 15 s rule replaced by the headset's pairing stage (`pa` in `ping`):
   locked or not heard, wait; not locked, the code.
3. The 3 s and 10 s rules removed: found is ARKit's `normal` with the map
   `mapped`; no give-up; "pair again" while still looking drops the kept
   map (`LiveSession.pairAgain`).
4. Not locked shows a banner ("Not lined up", Pair again) instead of the
   code (`CameraScreen.swift`, `PairAgainBanner`).

So now, by design, nothing ends a search that ARKit never finishes. That
is the stuck spinner. The person can still tap the headset pill and pair
again, which drops the map; the user did not know that, and it is not a
fix.

Also added for diagnosis: take-log lines `tracking` (ARKit's state and map
status at each change), `screen` (what the screen shows at each change),
and `unopened`/`videoRefused` and others in `link`. DEVELOPING.md lists
them. A `restoring` and a `notLinedUp` demo screen (`Demo.swift`).

Tests on the Mac (`apps/ios/OnlookerKit`, `swift test`): 47, all pass.
They use a fake camera that always finds its map; they do not cover
ARKit not finding it.

## What was wrong

The rules above were changed four times because the fault was under them.
The phone chose its screen from three guesses:

1. **A kept map meant a pairing.** The map was saved whenever tracking was
   good, paired or not, and `w` was written at every start. A phone that
   had never paired came back to a loading mark and no code.
2. **A silent headset, or one that said "locked", was locked for this
   world and drawing.** With no headset at all the phone waited for good.
   `lost` and `bye` were logged and changed nothing. A headset off the
   wearer's head goes on pinging "locked" from the link's own thread
   while its app draws nothing. And the headset said "locked" before it
   had compared worlds.
3. **`w` named the world ARKit was in.** The app did not handle ARKit's
   interruptions: after the background ARKit can start a new world by
   itself, `w` stayed, and the new world's map was saved over the kept
   one. A kept map that could not be read started a fresh world under the
   old `w`, and the app said the place was found.

From these, nine faults; each has a test now, or a line under "Still
open":

| Fault | Now |
|---|---|
| Loading mark for good with no headset | "Headset away": a banner, no mark |
| Loading mark for good with a headset that is gone, or off the head | The same; the headset says whether it draws (`dr`) |
| The background not handled | The app asks ARKit to find its place again; the same stage as after a restart |
| A kept map that cannot be read, taken for the kept world | A new world, and the code |
| "Found" needed the map `mapped` as well as tracking `normal` | Tracking `normal` alone |
| "Pair again" while searching dropped the map, and nobody could know | A "Pair again" button under the mark; it is what ends a search that does not end |
| The headset dropped a pairing without a word | It says `bye` with `forget`; the phone drops its record and shows the code |
| "Not lined up" could not show once pictures had arrived | It is its own stage |
| The headset said "locked" before comparing worlds | Its ping names the world its alignment was made in (`pw`); the phone compares |

DESIGN.md also said two things at once: no timer, and "normal for 3 s".
The second is gone.

## What was built (2026-12-15, uncommitted)

PROTOCOL.md, "Keeping a pairing" and "What the phone shows", states it.
In short:

- **Protocol.** `ping` gains `pw`, the world id the headset's alignment
  was made in, and `dr`, whether its app is drawing. The headset sends
  `bye` with `forget` when it drops its pairing.
- **Core.** The phone's stage is one value from one rule,
  `onlooker_phone_stage_of`: code, finding the room, headset away, not
  lined up, connecting, receiving. A made-up alignment (the stand-ins)
  follows any world.
- **iPhone app.** The session records a pairing only when a ping's `pw`
  equals its `w`, and keeps `w` only together with its map. A new world
  is made in one place (`LiveSession.newWorld`). The camera source
  handles ARKit's interruptions. The screen shows the stage.
- **Unity package.** It tells the link the alignment's world and whether
  it is drawing (not paused, and `OVRPlugin.userPresent`).
- **No timer decides a stage.** The link's own lost timers (PROTOCOL.md,
  "Losing the link") are the only times in it.

Checks, all on the Mac:

| Check | Result |
|---|---|
| The core's tests (`ctest`) | 119, all pass; also under ASan and TSan |
| The stage rule, row by row (`test_link.cpp`) | passes |
| The iPhone package's tests (`swift test`) | 52, all pass. On a loaded Mac two older tests failed (`picturesArriveAndRecord`, `keyFramesAreAThirtiethApart`): they measure times |
| The app's tests in the simulator | 17, all pass |
| The four new screens in the simulator (`-demo findingRoom` and the others) | looked at |
| The stand-ins against each other, 8 s | 30 pictures a second, 239 of 239 decoded |
| The headset test app builds (Unity, built-in pipeline) | builds, no C# errors |
| The iPhone app builds for the phone | builds |

The package's tests now use a camera that fails as ARKit does: it never
finds its place, it is interrupted, it cannot read its map.

The URP build of the test app was not built.

## The take (2026-12-15, 16:06 to 16:09)

Both apps installed over the old ones, their kept pairing from the first
build left in place. Logs on this Mac only: `build/takes/2026-12-15-comingback`.
Times are from the phone's take logs. The stage is logged twice a second,
so a time to a stage can read up to 0.5 s late.

| What happened | The phone showed | Number |
|---|---|---|
| Phone app opened, headset app not yet open | Finding the room, then "Headset away" | Place found at 2.07 s |
| Headset app opened (its kept pairing) | Connecting, then the pictures; no code | Pictures 1.1 s after its hello |
| Phone app in the background, twice | Connecting, then the pictures | 3.0 and 3.3 s away; pictures back 1.4 s after the return, both times |
| Headset taken off, twice | The pictures for about 15 s more, then "Headset away" | `dr` 0 at once; the last picture 14.6 and 14.5 s later |
| Headset put on again | The pictures | In the same half second as `dr` 1 |
| Headset app closed | "Headset away" | 0.8 s after its `bye` (the mark: 3 s) |
| Headset app opened again | The pictures; no code | 0.8 s after its hello |
| Phone app closed and opened, headset running | Finding the room, then the pictures; no code | Pictures at 2.04 s (proposed mark: 5 s); place found at 1.89 s |

30 pictures a second in the seconds with pictures (median), in both runs.
The kept map was found in 2 of 2 starts. The code never showed.

A headset that comes off goes on sending pictures until the system pauses
its app, and the phone shows them: pictures arriving are a fact. So
"Headset away" comes about 15 s after the headset is off, not at once.

Not tried in the take:

- Step 6: the app opened in another room, and "Pair again" under the
  loading mark. So a search that does not end, and the fresh world after
  it, are tested on the Mac only.
- A first pairing from the code with this build. The phone came up with
  the first build's kept world and the headset with its kept record, so
  the phone took its pairing from the kept record and never had to record
  one from `pw` (no `paired` line in the logs). The wearer did pair again
  in the same world (lock 2), and that closed as it should.
- A background long enough for ARKit to look for its place: both were
  about 3 s, and ARKit went on without looking.
- `bye` with `forget`: the headset never dropped its pairing.

## Still open

- **Why ARKit did not find a kept map in 3 of 7 starts** (the table
  above). Not looked into: this session's phone logs were not on the Mac.
  The app now waits without limit and the person can end the wait, so the
  fault no longer sticks the screen, but each failure still costs a
  pairing. The list under the table is still the list to work through.
  One cause is gone: a map is no longer saved before a headset is lined
  up, or while the phone is finding its place.
- **The settle after the place is found.** Spike 6 measured 3 to 4.5 cm
  off at first and 1 cm 5 s later. The poses say `s: 2` from the moment
  ARKit says `normal`, so content can sit a few centimetres off for some
  seconds. Not measured in the app. If the jump as ARKit settles is large,
  the "Lost its place" notice could come up wrongly: look for it in the
  next take.
- **A phone that is not running when the headset drops its pairing** does
  not hear the `bye`. At its next start it shows "Headset away" or "Not
  lined up", and the person pairs again from the banner.
- **A headset on a desk** (not worn) reads as "Headset away" on the
  phone. That is the intent; a desk test with the wear sensor overridden
  reads as worn.
- **What the take did not try** (the list at the end of "The take").
- The phone's log has each `bye` and each hello after the background
  three times, one line for each datagram. Cosmetic.

## The check on the devices

Marks, written before the take; its results are in "The take" above.
Steps 1 to 5 were done (3 with 3 s, not 10), step 6 was not. Each step
says what the phone must show.

1. Pair as usual. Pictures arrive.
2. Close the phone's app (swipe it away) and open it. Loading mark with
   "Pair again" under it, then the pictures, no code. Proposed mark, not
   agreed with the user: the pictures within 5 s of opening, by the take
   log (`restoring` to `screen` `receiving`). ARKit found its map in 1.96
   to 2.91 s in the four runs above that found it.
3. Send the app to the background for 10 s and bring it back. The same.
4. Take the headset off for 10 s. The phone: "Headset away". Put it on:
   the pictures, no code.
5. Close the headset's app. The phone: "Headset away" within 3 s. Open
   it: the pictures, no code.
6. Close the phone's app, walk to another room, open it. The loading mark
   stays. Tap "Pair again": the code.

The take logs of both devices afterwards.

## The devices, as left (at the report, before the new build)

Both apps installed with this session's builds and running: the test app
on the headset (paired, its alignment kept on the headset), the iPhone app
on its stuck spinner. The phone's kept pairing and map are in the app's
Application Support/Pairing; the logs in its Documents/Logs. The headset's
take logs are in the test app's files/onlooker folder. Nothing on the Mac
is left running.
