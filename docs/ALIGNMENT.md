# Aligning the phone and the headset

Research and plan, written before spike 3 and added to as spikes 3 and 4
reported. It is the record of the options and why this one was chosen. What
was settled in the end, with the rules and numbers to build from, is in
[DESIGN.md](DESIGN.md) under "Alignment". Where the two differ, DESIGN.md is
right: for example, a QR seen after pairing is now only scored, and no longer
joins the fit.

## The problem

The headset is the source of truth. All content lives in its coordinate system,
and every phone pose has to be converted into it. Each device tracks itself
well; what is missing is the conversion between the two.

Both devices measure gravity, so they already agree on which way is down. That
leaves four unknowns:

- the heading: how much one system is turned about the vertical against the other
- a 3D offset between their origins

and one more for timing: the offset between the two clocks.

A network connection cannot supply these on its own. It carries numbers, and
"the headset is at (1, 2, 3)" means nothing to the phone until one device has
physically observed the other, or both have observed the same thing. Every
option below is a different way of making that observation.

### How accurate it has to be

The target is content within about 1 cm of where it should be, 2 m from the
phone.

- An offset error moves everything by that same amount.
- A heading error grows with distance: 1 degree is 3.5 cm at 2 m. To stay inside
  1 cm at 2 m the heading must be right to about 0.3 degrees.

Heading is the hard part, and it decides which options are viable.

There are two ways to get a heading:

1. **From the orientation of one observed object.** Accuracy depends on the
   object's size. Spike 2 measured about 1.3 degrees of noise on a 5 cm QR code,
   with single readings off by 5 degrees. Not enough.
2. **From two or more positions some distance apart.** Accuracy is the position
   error divided by the distance between the points. With 3 mm of position error
   and points 1 m apart, the heading is good to about 0.2 degrees. Orientation
   of the observed object is never used.

McGill, Gugenheimer and Freeman (VRST 2020) reach the same conclusion for
aligning several headsets in one room: angular error dominates a one-point
alignment, and aligning to two points by position only removes it. Their rule
of thumb for the error at a distance `D` from the alignment points, with a
per-point error `Ep` and the points `S` apart, is `Ep * D / (S / 2)`. Three
millimetres, 1 m apart, gives 1.2 cm at 2 m from a single pair of points, and
less once several points are averaged.

## What existing tools do

| Tool | How it aligns | What to take from it |
|---|---|---|
| LIV, Meta's old capture tools | A three-click routine with a controller held at the camera lens | Tracked controllers are an accurate, camera-free way to get matched points. Needs a fixed camera |
| Reality Mixer (iOS, open source) | Controller tip touched to the phone camera, a second click after stepping back, then a manual nudge on the phone screen. A "moving camera" mode then updates from ARKit | The same touch method works for a phone, and ARKit can carry the alignment once it is set |
| Owlchemy Mobile Spectator (2018 prototype) | Point the phone at the headset from about 30 cm and tap Sync | A one-moment sync by proximity is the lowest-effort option, but nothing was published about its accuracy |
| Microsoft Spectator View | The phone shows a QR or ArUco marker, the HoloLens detects it, and both store that pose. Azure Spatial Anchors as an alternative | This is the one-reading design spike 2 tested. Their docs warn of "a less accurate transform" when tracking is poor |
| Meta shared spatial anchors, Apple shared spaces | Platform anchors shared between devices | Each works only inside its own ecosystem. No Quest to iPhone path |
| Niantic Spatial, MultiSet | Both devices localise against the same scanned map of the room | Works across Quest 3 and phones with no pairing gesture, but needs a prior scan, a commercial SDK and usually a cloud service |

## The options

Grouped by who observes what.

### A. The headset observes the phone

**A1. One QR pose.** Position and orientation from a single reading. Tested in
spike 2 and failed on orientation. Spike 4 uses a variant for quick pairing:
the middle value of six or more readings with the phone held still, without
the readings that are visibly tilted. That heading was 0.1 to 1.7 degrees from
the A2 heading in seven runs, and pairing takes 5 s.

**A2. Several QR positions.** The headset's built-in QR detection, positions
only, collected while the phone moves about a metre. Readings whose reported
size does not match the size stated in the payload are dropped; spike 2 showed
those are the bad ones (41% of readings, all at the wrong distance). Readings
arrive twice a second with no timestamp, so the fit also has to estimate how
late they are, or the phone has to pause at each point.

**A3. Our own detection on the passthrough cameras.** Meta's Passthrough Camera
API gives both front cameras at up to 60 frames a second with intrinsics, poses
and timestamps, at 20 to 40 ms latency. Finding the same marker corner in both
images gives its 3D position by triangulation, with a real timestamp and thirty
times the rate of A2. It needs the headset camera permission in the developer's
app and a detector we would have to ship.

### B. A tracked object touches the phone

**B1. Controller touch.** Touch the controller to the phone's camera and click,
at two or three spots. Controllers are the most precise position source the
headset has (no published figure; to be measured), and the touched point is the
camera itself, so no assumption is needed about where the
QR sits relative to the lens. Needs controllers in hand and a deliberate
gesture.

**B2. Phone held against a controller and moved.** Both trajectories are
recorded and matched. Gives dozens of points over a wide path and the clock
offset as a by-product. Holding the two together rigidly by hand is awkward.

**B3. Phone held against the headset.** Hold the phone flat on the visor and tap
Sync. One moment, no camera work, and the heading comes from the two devices'
own orientation. How repeatably a phone sits on a curved visor is unknown and
untested.

### C. The phone observes the headset

**C1. The wearer's head from the phone.** The phone is filming the wearer
anyway. Apple's 3D body pose, helped by LiDAR depth, gives the head position
relative to the camera. Matched against the headset's own position over a few
seconds of movement, this needs no gesture at all and keeps working during the
shoot, so it can also correct drift. No accuracy figures are published; a few
centimetres per sample is a reasonable guess, which averages down over hundreds
of samples.

**C2. The headset as a recognised object.** A trained detector for the Quest
itself. More accurate than a body pose, much more work.

### D. Both observe the same thing

**D1. A printed marker.** Both devices detect one large printed code. A big
marker gives a far better orientation than a phone screen, but it means printing
something, which goes against "plugged in".

**D2. The room itself.** The headset has the walls and floor from its room
scan; the phone finds planes with LiDAR. Matching wall directions gives the
heading, and the floor gives the height, with nothing to hold or scan. A
rectangular room leaves four possible headings; any rough hint picks the right
one. Needs the room scan to exist and enough wall in the phone's view.

**D3. A shared map service.** Niantic Spatial or MultiSet. Ruled out as a
default: commercial, and a dependency every user would need an account for.

### E. Other sensors

- **Compass.** ARKit can align to north, but indoor compass error is several
  degrees. Not usable.
- **Ultra-wideband.** The iPhone has it; the Quest does not.

## Comparison

| | Effort for the user | Works while filming | Extra requirements | Heading comes from | Build effort | Main unknown |
|---|---|---|---|---|---|---|
| A1 One QR pose | Glance at the phone | No | None | Marker orientation | Done | Single reading failed spike 2; several readings give 1 to 2 degrees (spike 4) |
| A2 QR positions | Move the phone about 1 m for a few seconds | No | None | Points apart | Small | Reading delay; position accuracy |
| A3 Own detection | Same as A2, faster | No | Headset camera permission | Points apart | Large | Detector and its cost |
| B1 Controller touch | Two or three touches | No | Controllers | Points apart | Small | Clumsiness |
| B3 Phone on visor | One tap | No | None | Device orientation | Small | Repeatability |
| C1 Head from phone | None | Yes | LiDAR iPhone | Movement over time | Medium | Accuracy of the head position |
| D2 Room matching | None | Yes | Room scan on the headset | Wall directions | Medium | Robustness in real rooms |

"Works while filming" matters more than it looks. During a shoot the phone's
camera points at the wearer, so its screen faces away from the headset and the
QR cannot be seen. Only C and D can refine or repair the alignment once
recording has started.

## Recommendation

**Design the alignment as one solver with interchangeable sources.** The solver
takes matched points (a position in headset coordinates, the phone's position
at the same moment) plus gravity, and returns heading, offset, clock offset and
the leftover error. Where the points come from is a separate, swappable part.
This keeps the choice open and lets several sources be combined.

**Start with A2 and B1 together.**

- A2 is the default path: nothing extra to hold, and every piece already
  exists. The QR already does the connection, so alignment continues from the
  same gesture.
- B1 is cheap to add and is the most accurate source available, so it doubles
  as the reference that tells us how good A2 really is. It also stays as a
  precise fallback for people who want it.

**Keep C1 for later, as the upgrade.** It is the only low-effort option that
works during the shoot. It deserves its own spike once the basics are proven.

**Skip for now:** A3 (large, only worth it if A2's rate or delay proves to be
the limit), D2 (promising but needs a room scan), B3 (try it for free in spike
3, since it only needs a button).

## Plan for spike 3

Question: aligned from gravity plus a few matched positions, does a virtual
object stay glued to the moving phone?

### What gets built

1. **iPhone app** (throwaway, Swift, ARKit):
   - world tracking, gravity aligned
   - shows the pairing QR: address, port, key and the code's true size
   - accepts one connection and streams its camera pose with timestamps
   - answers clock-sync pings
2. **Headset app** (throwaway, Unity), extending spike 2:
   - reads the QR, connects, syncs clocks
   - source A2: collects size-checked QR positions
   - source B1: records the controller tip position on a trigger press
   - the solver, run separately on each source
   - draws a box at the phone's converted pose and shows the leftover error
3. **Analysis script**, as in the earlier spikes.

### What gets measured

| Measure | How | Pass mark |
|---|---|---|
| Leftover error of the fit | Reported by the solver | Under 1 cm |
| Repeatability | Pair five times in one session without restarting either app; the five results should be identical | Heading within 0.3 degrees, offset within 1 cm |
| A2 against B1 | Solve from each source in the same session and compare | Agree within 0.3 degrees and 1 cm |
| Delay of QR readings | Estimated by the fit | Recorded, no pass mark |
| Glued to the phone | The box drawn on the phone, watched in passthrough and logged, over a 2 minute handheld take | Within about 1 cm at 2 m |
| Drift | Re-pair at the end and compare with the start | Recorded |

Repeatability is the key number: it needs no ground truth, and it is exactly
what a user will experience.

### Known risks

- **Where the QR is relative to the lens.** ARKit reports the camera's pose, but
  the headset sees the centre of the QR on the screen, several centimetres away.
  The offset comes from the phone's dimensions and its orientation. B1 does not
  have this problem, which is another reason to run both.
- **Reading delay in A2.** If it cannot be estimated reliably, the gesture
  becomes move, pause, move, pause.
- **ARKit drift.** There are recent developer reports of drift on LiDAR iPhones
  on current iOS versions. The drift measurement will show whether it matters
  at room scale.
- **Local network prompts.** iOS asks permission for local network access on
  first run.

### Order of work

1. iPhone app: ARKit pose stream and QR. Check poses arrive on the Mac.
2. Headset app: connection and clock sync. Check round-trip time.
3. Solver, tested on synthetic points first.
4. Sources A2 and B1, then the measurements above.

## Staying aligned after pairing

Written after spike 3. The requirement, in the user's words: scan once, then put
the phone anywhere. Someone else films while walking around, or it sits on a
tripod, or the app goes to the background for some minutes and comes back. The
connection stays alive and nothing is recalibrated.

### What pairing gives, and what it does not

Pairing solves one conversion between the phone's coordinates and the
headset's. Spike 3 showed that works to about a centimetre. The conversion
stays right only for as long as each device keeps its own coordinates fixed to
the real room. Neither does that by default:

| | What moves its coordinates |
|---|---|
| Phone (ARKit) | Slow drift while moving. Sudden corrections when it recognises a place (9 to 15 cm seen in spike 3). The session pauses when the app is in the background or the camera is covered, and it has to find its place again afterwards |
| Headset (Quest) | Recentring. Taking the headset off and on. Loss of tracking |

So the problem is not the conversion. It is that the two things being converted
between can each shift on their own.

### Options

**1. Origin to origin.** What spike 3 does: the conversion is between the two
devices' origins. Any shift in either one breaks it, and nothing notices.

**2. Anchor to anchor.** Both platforms have the same tool for this. An anchor
is a point the device pins to the real room and keeps pinned as its map
improves. On the Quest it survives recentring and can be saved; Meta
recommends anchors for keeping a tracking space consistent, and for content
within 3 m of the anchor. In ARKit, anchors are updated as the map is refined,
and Apple recommends placing content on anchors and not in raw world
coordinates. Each device creates an anchor, and the conversion is stored
between the two anchors. From then on each device talks in terms of its own
anchor. Neither ever has to see the other again. The anchors need not be at
the pairing spot: once the conversion is known, the headset can create one
wherever the content is, and the phone creates its twin at the converted
position.

**3. Saved maps.** An extension of option 2. The phone saves its map
(`ARWorldMap`) and the headset saves its anchor. The pairing then survives
closing both apps, and returning to the same room another day needs no scan.

**4. Continuous observation.** The phone keeps locating the wearer in its
picture (option C1 above). It corrects everything, but only while the wearer is
in view, and it is the most work. Not needed for this requirement.

**5. A shared map service.** Ruled out earlier: commercial, and an account for
every user.

### How option 2 handles each case

| Case | What happens |
|---|---|
| Someone films while walking around | ARKit tracks throughout. Its small corrections move the anchor with the map, so the conversion follows |
| Tripod | The easiest case: nothing moves |
| App in the background for minutes | No poses while it is away. On return ARKit finds its place again from what the camera sees, and the anchor comes back with it. The connection resumes with the key from the QR; no scan |
| Phone carried in a pocket | The same as the background case |
| Headset recentred, or taken off and on | The headset's anchor stays on the real room; the conversion follows |
| Phone returns somewhere it has never seen, such as another room | It cannot find its place. A new scan is needed. This is a physical limit |
| Dark room | The phone cannot track. The app should say so. Also a physical limit |

### The pairing spot is not the filming spot

People will pair wherever they happen to stand, then film somewhere else in
the room. Two different things follow from that, and anchors only help with
one.

- **Staying aligned** does not depend on the pairing spot. The conversion
  covers the whole room, and anchors can be placed where the content is.
- **How accurate the conversion is** does depend on it. The heading comes from
  QR positions spread over about 50 cm of arm's reach, so any heading error is
  multiplied by the distance from the pairing spot. Spike 3 measured about
  5 mm of error per metre. Each device's own map also bends slightly across a
  room. Pair in one corner and film 4 m away, and the estimate was 2 to 3 cm.

Run 7 of spike 3 measured it: 48 mm at 3.2 m from the pairing spot, against
3 mm at the spot itself. Heading was the smaller part (0.4 degrees, 23 mm). The
larger part was scale: the phone measured the walk 1.2% shorter than the
headset did, which is 38 mm over 3.2 m. Pairing cannot see a scale error,
because across arm's reach it is under half a millimetre.

One more sighting of the QR at the far spot removes most of it. With a scale
added to the fit, the replay of run 7 leaves 1 mm at the pairing spot and 8 mm
at the far spot. The spike now does this live: any later sighting is scored
first and then joins the fit. A phone filming with its rear camera has its
screen turned away from the wearer, so this only helps before filming starts.

If that turns out to be too much, the fix is to take the heading from
something as big as the room and not from arm's reach. Both devices already
share gravity. Both can also find the floor and the walls: the headset from
its room scan, the phone from ARKit's planes. The floor fixes the height
everywhere, and one wall direction fixes the heading with a baseline of metres.
The QR then only has to supply the connection and the horizontal position.
This is option D2 above, used to refine the pairing, not to replace it. It
needs no gesture and no view of the other device. Its accuracy depends on how
good the headset's walls are, which is unknown.

### What run 7 showed about staying aligned

The headset side held: with the spatial anchor there was no recentre and no
drift at the pairing spot over a minute. The phone side did not. At 178 s ARKit
corrected its map by 12 cm in one frame while reporting normal tracking, and
from then on the alignment was 6 to 8 cm off everywhere, the pairing spot
included. Option 1 therefore lasts only until the phone's next map correction,
and nothing announces that correction except the jump in the pose itself.

That leaves two ways to stay aligned without showing the QR again. Both give
the phone something fixed to the room to hold on to.

- An ARKit anchor placed at pairing (option 2). It moves with the phone's map
  when the map is corrected. Whether it moves by the right amount is not known.
- The room itself. Both devices can measure the same walls and floor at any
  time, so every correction on either side shows up as a wall that moved. The
  spike now records the headset's room scan and the phone's planes in the
  same session file, to see how closely they agree.

### What run 8 showed about the walls

They do not agree closely enough, at least as ARKit reports them. The headset's
room scan is steady: over five minutes it moved 1 to 3 cm and 0.3 degrees
against the spatial anchor. ARKit's planes are not: a single wall plane wanders
by 2 to 25 cm and 1.5 to 12 degrees in the phone's own coordinates as it grows,
leans 2 to 5 degrees from vertical, and opposite walls come out 4 degrees from
parallel. Aligning on the walls alone was 87 mm off at the pairing spot and
135 mm off in the median, twice as bad as leaving the pairing untouched.

The same run showed how much the phone drifts when carried: 5 to 14 cm within
five minutes, with the error back at the pairing spot at 50 mm. This is
ordinary drift of the phone's tracking, about half a percent of the distance
walked, and nothing measured at pairing can remove it.

So with the phone carried around, something has to keep telling the phone
where it is. Three candidates are left.

- The phone sees the headset (option C). The wearer is in the picture whenever
  the phone is filming, and the headset knows where it is. One sighting fixes
  the phone's position across the line of sight, which is the direction that
  shows in the video. Not tried.
- A printed marker fixed in the room that both devices read (option D1).
  Simple and well understood, but it is one more thing to set up.
- The phone's raw depth against the headset's walls, without ARKit's planes.
  Needs a phone with a depth sensor and bare walls in view. Not tried.

With the phone standing still after pairing, none of this may be needed. That
case has not been measured over minutes.

### Decision

Two modes (2026-12-05).

- **Still.** Tripod, or held in one place. Pair once, close to where the phone
  will film, and use that alignment as it is. Scanning the QR again re-syncs.
  In run 8 a phone that stayed put changed by under 4 mm in 35 s, at the
  pairing spot and 3.3 m away alike. This is the first release.
- **Moving.** The phone's pose is corrected all the time from its depth sensor,
  its camera and what the headset knows (the room scan, the head and the
  hands). Which of these, and how they are combined, is for a later spike.

Controllers on the phone, printed markers and other extra hardware are out.
The video always comes from the back camera.

### What is not known yet

- How well a phone that stands still after pairing holds over several minutes.
- Which signals the moving mode needs, and how accurate each is at 2 to 3 m.
- How close ARKit lands after minutes in the background, and how long it takes.
- Whether an ARKit anchor really absorbs the jumps seen in spike 3. One
  developer report says the world origin was no longer restored after
  relocalising against a saved map on a later iOS version, which is a reason
  to rely on anchors and not on the origin, and a reason to measure.
- How the Quest's anchor behaves through recentring and a headset removal.

### How to measure it

After pairing, the QR is still a free check. Whenever the phone's screen faces
the headset, one reading shows the current error without changing anything. So
each case above can be scored: pair, do the thing (background the app for three
minutes, recentre, walk the phone around the room), then look at the QR and
read off the error.

## Sources

- [LIV: calibrating your camera](https://help.liv.tv/hc/en-us/articles/360016507779)
- [Reality Mixer instructions](https://github.com/fabio914/RealityMixer/blob/main/Instructions.md)
- [Owlchemy Labs: Mobile Spectator](https://owlchemylabs.com/owlchemy-mobile-spectator-ar-spectator-camera/)
- [Microsoft Spectator View: spatial alignment](https://microsoft.github.io/MixedReality-SpectatorView/src/SpectatorView.Unity/Assets/SpatialAlignment/README.html)
- [McGill, Gugenheimer, Freeman: A Quest for Co-Located Mixed Reality (VRST 2020)](https://eprints.gla.ac.uk/224062/1/224062.pdf)
- [Meta: Passthrough Camera API overview](https://developers.meta.com/vr/documentation/unity/unity-pca-overview)
- [Meta: QR code tracking in MR Utility Kit](https://developers.meta.com/vr/documentation/unity/unity-mr-utility-kit-qrcode-detection)
- [Apple: 3D body pose in Vision (WWDC23)](https://developer.apple.com/videos/play/wwdc2023/111241/)
- [Niantic Spatial SDK on Meta Quest 3](https://nianticspatial.com/blog/niantic-spatial-sdk-meta-quest-3-passthrough-camera-api)
- [MultiSet developer page](https://multiset.ai/developers)
- [Apple developer forum: world tracking drift on LiDAR devices](https://developer.apple.com/forums/thread/827240)
- Spike 2 results: [FINDINGS.md](../spikes/FINDINGS.md)
- [Meta: spatial anchors best practices](https://developers.meta.com/vr/documentation/unity/unity-spatial-anchors-best-practices)
- [Apple: tracking state reason, relocalizing](https://developer.apple.com/documentation/arkit/arcamera/trackingstate-swift.enum/reason/relocalizing)
- [Apple: Understanding ARKit Tracking and Detection (WWDC18)](https://developer.apple.com/videos/play/wwdc2018/610/)
- [Apple: Evolve your ARKit app for spatial experiences (WWDC23)](https://developer.apple.com/videos/play/wwdc2023/10091/)
- [Apple developer forum: world map loading differs between iOS versions](https://developer.apple.com/forums/thread/690668)
