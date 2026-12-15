# Onlooker protocol

What the headset and the phone say to each other.

**Version 0** is described here. It is what the spike 5 apps speak, with two
changes, and it is proven end to end (`spikes/FINDINGS.md`, spike 5). Version 1
("Version 1", below) is proposed for step 7. Nothing in it is built yet.

The first change (2026-12-13) is what a video frame's timestamp means, and two
bytes of the packet's header that say which pose the frame was drawn from
("The timestamp and the pose age", below). It was made after step 6's first
take (DESIGN.md, "Step 6's first take"). The spike 5 apps leave the two bytes
at zero and stamp a frame with its pose's time; a receiver reads that as
before.

The second change (2026-12-14) adds the app's sound: a fourth kind of packet
on the video channel, and a field in `info` by which the phone says it takes
them ("Sound", below). A headset sends none to a phone that does not say so,
so the older apps go on working. One take on the devices has the sound in
the recording, unbroken (2026-12-14; DESIGN.md, "Sound").

The third change (2026-12-14) lets the phone send its `info` again by
itself, so the person can switch the headset's sound on and off in the
phone's settings without pairing again ("Phone to headset", below). A
headset already took `snd` from every `info` it got. Tested in the core;
not yet in a take.

The fourth change (2026-12-14) lets a frame carry how far its content is
from the phone's lens, so the phone can put a real thing in front of
content that is behind it: a field in `info` by which the phone asks for
it, a bit in the frame's header that says a frame has it, and where it
sits in the frame ("Distances", below). A headset sends none to a phone
that does not ask, so the older apps go on working. One take on the
devices has a real hand in front of content and content in front of an
arm, by it (2026-12-15; DESIGN.md, "Depth").

The fifth change (2026-12-15) lets the phone ask for pictures without the
hands the headset draws: a field in `info` (`noh`, below). The phone's
camera already shows the real hands, and the drawn ones never sit quite
on them. What the wearer sees does not change. A headset that does not
know the field draws its hands as before. **Built**: tested in the
core, and on the headset's desk with stand-ins for hands (2026-12-15;
DESIGN.md, "The headset's drawn hands, out of the picture"), and one
take with Meta's hands the same day.

The two spike apps are throwaway code, but they are the truth for any detail
this page leaves out. The two stand-ins are test tools built on the core's
link, so their messages and timers are the core's. They leave out what a
test does not need: the stand-in phone sends 30 poses a second, every one a
key pose, with a fixed epoch, and never resets its tracking; the stand-in
headset plays a recorded stream, one packet for each picture the core asks
for from made-up frames at 72 a second, and never pairs again.

| Side | File |
|---|---|
| Phone, control and video in | `spikes/05-hardware-encode/ios/Sources/Model.swift`, `Decoder.swift` |
| Headset, control | `spikes/05-hardware-encode/quest/Assets/Spike/PhonePoseSpike.cs` |
| Headset, video out | `spikes/05-hardware-encode/quest/Assets/Plugins/Android/OnlookerEncoder.java`, `Assets/Spike/Pack.shader` |
| Stand-in phone | `core/tools/fake_phone.cpp` (replaces spike 5's `fake_phone.py`) |
| Stand-in headset | `core/tools/fake_headset.cpp` (replaces spike 5's `fake_headset.py`) |

## Roles

The phone listens; the headset connects. Both are on the same local network.

| Channel | Transport | Port on the phone | Carries |
|---|---|---|---|
| Control | UDP | 47800 | Pairing, clock sync, the phone's camera pose |
| Video | TCP | 47801 | The headset's extra view, encoded |

The headset learns the phone's address from the QR code. The phone sends
control messages back to whichever address last sent it a `hello`.

## The pairing QR

The phone shows a QR code holding this text:

```
onlooker://pair?h=<IPv4 address>&p=<control port>&k=<key>&s=<size>
```

| Field | Meaning |
|---|---|
| `h` | The phone's address on the local network |
| `p` | The control port, 47800 |
| `k` | A random key of 16 characters from `a-z0-9`, new each time the app starts. Version 0 does not check it |
| `s` | The printed width of the code in millimetres, 50 |

The code must be drawn at exactly the size `s` states, measured across the
code itself, without the quiet zone. The headset drops every reading whose
measured width differs from `s` by more than 3%: in spike 2 those were the
readings at the wrong distance, 41% of all. Error correction level M.

The phone redraws the code when its address changes.

## Control channel

Each UDP datagram is one JSON object in UTF-8. The field `t` names the message.
Unknown fields must be ignored. Unknown messages must be ignored.

### Headset to phone

| `t` | Fields | When |
|---|---|---|
| `hello` | `reset` (bool, optional) | First message after reading the QR, with `reset: true`. Repeated without `reset` every 0.5 s until an `info` with both `lever` and `intr` has arrived |
| `ping` | `id` (int), `ts` (number: headset clock, seconds), `pa` (int, optional), `pn` (int, optional), `pw` (string, optional), `dr` (int, optional) | Every 0.2 s for the first 25, then every second, and at once when `pa`, `pn`, `pw` or `dr` changes |
| `bye` | `forget` (bool, optional) | Version 1: the headset's app is closing ("Ending") |

In version 1, `hello` also carries `v: 1`, and its first one has no `reset`
when the headset comes back to a kept pairing ("Keeping a pairing").

`hello` with `reset: true` makes the phone restart its tracking with a clean
map and count a new epoch (see `pose`). Pairing starts from a clean map so the
phone has no older map to snap back to.

`ping` says where the headset's pairing stands, so the phone can show it:

- `pa`: 0 waiting for readings of the code, 1 lining up (readings are being
  fitted; also while pairing again, with the old alignment still in use),
  2 locked.
- `pn`: how many times the alignment has locked since the link started. It
  goes up by one at each lock, the first pairing and each pairing again.

Both are absent from a headset that does not send them; the phone then
knows nothing of the pairing and says so by not saying it. Added
2026-12-13 to version 0 as optional fields, which both sides already
ignore when unknown: the phone could not tell when pairing again had
ended, and the person held the code up long enough for the headset to
start a third pairing (DESIGN.md, "iPhone app"). When `pn` goes up while
the phone shows the code again, it closes the code, which also stops the
headset from seeing it and starting another pairing.

Version 1 adds two more, so that the phone goes by what the headset says
and never by a guess ("What the phone shows"):

- `pw`: the world id (`w` of the phone's `info`) that the headset's
  alignment was made in. Absent while the headset has no alignment. It is
  there from the first lock on, and stays while pairing again, when the
  old alignment is still in use. `pa: 2` alone does not say which of the
  phone's worlds the lock is for; `pw` does.
- `dr`: 1 while the headset's app is drawing its frames, 0 while it is
  not: the app is paused, or the headset is off the wearer's head. The
  link's own thread goes on pinging then, so a ping by itself does not
  say that pictures can come. Absent: not said.

A side that hears nothing of these knows nothing, and must not take
silence for "locked" (the phone did until 2026-12-15, and showed a loading
mark for good).

### Phone to headset

| `t` | Fields | When |
|---|---|---|
| `info` | `model` (string), `qrMM` (number), `lever` (3 numbers), `intr` (6 numbers, absent until the first camera frame), `snd`, `dep`, `noh` (ints, each may be absent), `pt` | Answer to each `hello`. Also by itself when what it says has changed: at once, and again after each of the next 3 `ping`s, since a datagram can be lost |
| `pong` | `id`, `ts` (both copied from the `ping`), `pt` | Answer to each `ping` |
| `pose` | `pt`, `p` (3 numbers), `q` (4 numbers), `s` (int), `e` (int), `k` (int) | Every camera frame: 60 a second, or 30 when the phone slows its camera |
| `bye` | `forget` (bool, optional) | Version 1: the phone's session is stopping ("Ending") |

`pt` is always the phone's clock in seconds: the time since the phone started,
which is the clock its camera frames are stamped with. `pose`, `pong` and
`info` must all use that one clock, or the offset the headset works out means
nothing. In `pose` it is the timestamp of the camera frame the pose belongs
to, sent with five decimals.

`info`:

- `model`: the hardware name, for example `iPhone16,1`.
- `qrMM`: the code's width in millimetres, the same value as `s` in the QR.
- `lever`: from the lens of the back camera to the centre of the QR on the
  screen, in millimetres, in the phone camera's frame (below). The phone's
  tracking reports the lens; the headset sees the QR. The value depends on
  the phone model. Measured for the iPhone 15 Pro: `[47, -21, 8]`.
- `intr`: `[fx, fy, cx, cy, width, height]`, the back camera's focal lengths
  and centre in pixels of an image `width` by `height`, y running down. The
  headset builds the extra camera's projection from these.
- `snd`: 1 if the phone takes sound packets on the video channel ("Sound").
  Absent or 0: it does not, and the headset sends none. A phone that does
  not know the packet would close the connection on the first one. The
  headset goes by the newest `info`: a phone whose person turns the
  headset's sound off or on sends its `info` again. `lever` and `intr` are
  read once for each pairing.
- `dep`: 1 if the phone takes frames that carry distances ("Distances").
  Absent or 0: it does not, and the headset sends none. A phone that does
  not know them would close the connection on the first such frame's
  header, and would tint its picture if it did not. The headset goes by
  the newest `info`, as with `snd`.
- `v`: 1, in version 1.
- `w`: version 1, the phone's world id, 16 hex characters ("Keeping a
  pairing").
- `noh`: 1 if the phone wants its pictures without the hands the headset
  draws for the wearer. Absent or 0: the pictures have them, as the app
  draws them. It is about the picture sent to the phone only; the wearer
  sees their hands either way. The headset leaves out what it can tell
  is a drawn hand: which things those are depends on the engine and the
  headset's SDK, and is the wrapper's to know (the Unity package: Meta's
  own hand components). Hands an app draws its own way stay. The headset
  goes by the newest `info`, as with `snd`.

`pose`:

- `p`: position of the back camera's lens, metres.
- `q`: its rotation as a quaternion `[x, y, z, w]`.
- `s`: tracking state. 2 normal, 1 limited, 0 none. The headset uses only
  poses with 2.
- `e`: epoch. It goes up by one whenever the phone's coordinate system may
  have changed: after a reset, and whenever the pose jumps (below). Poses
  from different epochs must not be mixed or interpolated across.
- `k`: 1 if the phone kept this frame's camera image for the picture, else 0.
  Key frames are a thirtieth of a second apart, which gives 30 pictures a
  second: every second frame of a camera at 60 a second, and every frame
  when the phone slows its camera to 30 (an iPhone did, 11 minutes into a
  session, 2026-12-14; until then the phone took every second frame
  whatever the rate, and the pictures fell to 15). The headset renders the
  extra view only from key poses.

The phone raises the epoch when the step between two frames differs from the
step before it by more than 2 cm. A hand cannot do that within one frame; the
phone's tracking correcting its map can.

### Coordinates

`p` and `q` are in the phone's own tracking space as ARKit reports it with
gravity alignment: right-handed, y up, metres. The camera's frame is the
sensor's: x along the long side of the phone towards its bottom edge, y to
the right of the screen as its user sees it, z out of the screen, so the lens
looks along -z. The image is landscape, also when the phone is held upright.

This is the wire's convention whatever the devices are. It is OpenXR's as
well, and the one the core library works in, so the core takes `p`, `q` and
`lever` as they arrive (`lever` divided by 1000, to metres). A phone whose
tracking reports something else converts before sending.

An engine with another convention converts in its own plugin, where it hands
values to the core and takes them back. Unity is left-handed:

```
position (x, y, z)     <->  (x, y, -z)
rotation (x, y, z, w)  <->  (-x, -y, z, w)
```

After that a Unity camera given the pose looks along +z, and the rendered
image has the same landscape orientation as the phone's camera image.

The code on the screen is drawn upright at the centre of the screen, with the
phone held upright. In the camera's frame its right is +y and its top is -x.
The headset relies on this when it takes the heading from the code's
rotation. Version 0 has no field for it (see the end of this page).

### Clocks

The two clocks are unrelated. The headset estimates the difference from the
pings:

```
round trip = arrival time of the pong - ts
offset     = pt - (ts + arrival time) / 2          (phone time minus headset time)
```

It uses the offset of the quickest of the last 30 round trips. The clocks
drift apart by about 2 ms a minute, which is why old pings are forgotten.
Measured round trip: 5 ms.

The offset is needed for one thing only: matching a QR reading, which the
headset times with its own clock, to the phone pose of the same moment.
The picture does not use it (next section).

## Video channel

The headset opens one TCP connection to port 47801 and writes packets. The
phone writes nothing back.

### Packet

A header of 24 bytes, little-endian, then the payload.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | The characters `OLV1` |
| 4 | 1 | Kind: 0 stream settings, 1 key frame, 2 other frame, 3 sound |
| 5 | 1 | Codec, in the low 7 bits: 0 H.264, 1 HEVC. The top bit (128) set: the frame carries distances |
| 6 | 2 | Pose age: unsigned, in tenths of a millisecond. 0: not said |
| 8 | 2 | Width of the picture in pixels |
| 10 | 2 | Height of the picture in pixels (the colour half, see below) |
| 12 | 4 | Payload length in bytes |
| 16 | 8 | Timestamp: 64-bit float, seconds |

The payload is the encoder's output as it comes: units separated by start
codes (Annex B). Key frames carry the stream settings (parameter sets) in
front, so a decoder can start at any key frame. A key frame is sent every
second. There are no frames that depend on later ones.

The phone refuses payloads over 8 MiB and closes the connection on a bad
header.

A sound packet (kind 3) has the same 24 bytes, with other fields from 5 to
11:

| Offset | Size | Field |
|---|---|---|
| 5 | 1 | Format: 0, whole numbers of 16 bits with a sign, little-endian |
| 6 | 2 | Channels: 1 or 2 |
| 8 | 4 | Samples a second, for each channel |

Its payload is the samples, the channels taking turns (left, right, left,
...). Its length is a whole number of samples for every channel. See
"Sound".

### The timestamp and the pose age

A frame's timestamp is the moment its content stands for, in the phone's
clock: where things were, or were expected to be, at that moment. The phone
lays the frame over the camera image it took nearest that moment.

The headset does not draw from old tracking. It draws each of its frames
for a moment a little ahead, when the frame is shown, and its hands are
where it expects them then. So the headset picks, for each of the phone's
key images, the one of its frames whose moment is nearest (DESIGN.md, "How
one frame travels"), draws the extra view in it, and stamps the picture
with that frame's moment: the headset's time for it plus the clock offset
("Clocks"). The stamp is within half a headset frame of the key image's
`pt`: 6.9 ms at 72 frames a second (measured: 2.9 ms median, 6.9 ms at
most, desk run, 2026-12-13). The headset sends one picture for each key
image and never two for the same one.

The key image's time is not known when its picture is drawn: the phone's
camera hands an image over some 41 ms after taking it. The headset works
out the key images' rhythm from the key poses it has, and looks ahead.

The pose age says which of the phone's poses the picture was drawn from:
that pose's `pt` is the timestamp minus the age. It is the newest pose the
headset had, some 70 to 90 ms before the timestamp (measured on the desk),
and it need not be a key pose. The phone knows how its camera was turned
then and how it is turned in the key image, and moves the picture by the
difference before drawing it. An age of 0 means the headset does not say:
the picture was drawn from the pose taken at the timestamp, and is drawn
as it is. That is what spike 5's apps send. The longest age the field
holds is 6.5 s; the headset draws nothing from a pose older than 0.5 s.

The headset passes the timestamp through the encoder as the frame's
presentation time in whole microseconds, so it comes back equal to within
a microsecond, not bit for bit. The pose age does not go through the
encoder; the sender keeps it beside the timestamp.

The phone keeps its last 24 key images (0.8 s) under their times. When a
frame arrives it looks for the image taken nearest the timestamp, within
half the time between two key images. If that image is still to come,
which is usual, the frame waits for it. A frame with no image is dropped.
Delay in the network or the encoder cannot misalign the picture; it only
makes it later. The clock offset now matters: an error in it moves every
picture's moment by as much ("Clocks": it is good to a millisecond or two).

### Sound

The headset sends the sound its app makes, as the app mixed it for the
wearer's ears, so the phone's recording has it. Only to a phone whose `info`
has `snd: 1`, and only once the clock offset is known. The phone puts it in
the recording and does not play it: the headset's speakers are in the same
room.

Packets go as the sound is made, between the video's packets, each whole.
One packet is one block of the app's sound engine: 512 samples at 24,000 a
second on the Quest 3 with Unity, 47 packets a second (measured,
2026-12-14). Nothing is compressed: at that rate two channels are
0.77 Mbit/s beside the picture's 12.

A sound packet's timestamp is the moment its first sample is played, in
the phone's clock, the same clock a frame's timestamp is in. So a sound and
the picture of what made it lie as far apart in the recording as they did
for the wearer. The headset knows the moment it hands the sample to its
sound engine, and adds how long the engine, the system and the speakers
take after that: about 95 ms on the Quest 3 with Unity (measured
2026-12-14; DESIGN.md, "Sound"). This matters most when the phone also
records with its own microphone, which hears the headset's speakers: a
timestamp without it puts the app's sound in the recording twice, 100 ms
apart.

Samples follow one another without gaps: a packet's timestamp is the one
before it plus that packet's samples, to within a millisecond or two (the
clock offset moves by that much). A packet may be lost: the headset leaves
sound out when its queue is full, and the phone drops the oldest it has not
taken. The phone therefore keeps count. When a packet's timestamp is off
from the count by more than half the packet's own length, it puts silence
in the gap, or leaves out the samples that overlap, and counts on from
there.

### The frame

One video frame holds the extra view twice: colour on top, alpha below.

```
+--------------------+
|       colour       |   width x height
+--------------------+
|   alpha, as grey   |   width x height
+--------------------+
```

- The encoded frame is `width` by `2 * height`. The header states `width` and
  `height` of one half. The half must have the shape of the phone's camera
  image (`intr` width to height, 4:3 on the iPhone): the phone scales it by
  width only. Proven end to end: 1440 by 1080. 1920 by 1080 was encoded and
  sent on the desk to measure cost and was never drawn on a phone; it would
  not line up.
- Colour is multiplied by alpha (premultiplied), encoded with the sRGB curve,
  BT.709, video range (16 to 235).
- Alpha is a plain number from 0 to 1 written as brightness in video range.
  Its colour-difference values are neutral (128).
- The compositor works in linear light:
  `result = colour + camera * (1 - alpha)`.

Encoder settings used in spike 5: constant bit rate 12 Mbit/s, 30 frames a
second, key frame every second, no B-frames, real-time priority.

### Distances

A frame whose header has the top bit of the codec byte set also says how
far its content is from the phone's lens. The headset sets the bit, on
every packet of the stream, only for a phone whose `info` has `dep`.

- Where: the blue colour difference of the alpha half, which is otherwise
  128. In the encoded frame's colour-difference plane that is the lower
  half of the rows, the first value of each pair. The red difference there
  stays 128. One distance stands for two by two pixels of the picture.
- What: the distance from the lens to the nearest solid content drawn in
  those pixels, measured along the way the lens looks (not along the
  ray), in metres. The headset has it from the extra view's depth as it
  is once the solid content is drawn, before the see-through content.
- See-through content has no distance of its own, also where it writes
  depth. Behind it the distance is the solid content's, or none. (Meta's
  drawn hands are see-through and write depth. With their distance in the
  frame, a real hand in front of a cube could not be told from the hand
  drawn on it: one take, 2026-12-14, DESIGN.md, "Depth".)
- How: video levels 16 to 240 laid evenly over 0 to 5 m, so one level is
  2.2 cm. 240 is 5 m, farther, or no distance: nothing solid drawn there.
- The phone takes a level within 4 of 240 as far: the encoder moves a
  level by 1 where the content is smooth and by more at edges (measured,
  DESIGN.md, "Depth").
- Alpha is the alpha half's brightness alone. A phone that reads that half
  as a colour image must take the brightness out of it first.

What the phone does with a distance is its own business. The first rule,
in the core for every phone (`onlooker_real_in_front`): where the phone
sees a person, and its own depth for that place is nearer than the
content's distance by more than a margin, the camera image shows in place
of the content. Content with no distance stays in front, as before: so
the headset's drawn hands stay on the real hands they lie on, where
nothing solid is behind them. The margin covers what the two depths
disagree by.

The numbers (the range, the levels, the margin) are the core's, in one
place; a wrapper asks for them (`onlooker_depth_rule_get`).

## Version 1

**Built, 2026-12-15, for step 7; tested on the Mac only.** The core, the
Unity package and the iPhone app speak it; the core's tests and the
stand-ins check it over the loopback address. Not yet run on the devices,
so nothing below is proven in a take. It answers the first four rows of
the table at the end of this page, and Privacy, which the user decided
(2026-12-15): version 1 encrypts. Spike 6 (FINDINGS.md) measured that a
restarted app can find its room again.

In short:

1. Every message and every video packet is encrypted and signed with keys
   made from the QR's `k`. A message that does not open is dropped.
2. Each side keeps its pairing when its app is killed, and comes back
   without a scan.
3. Each side notices a peer that has gone quiet, says so, and the headset
   keeps calling until the phone answers.
4. A side that closes on purpose says `bye`.

### The QR

Unchanged, plus `v=1`. A version 0 headset ignores the field, sends a
`hello` in the clear, and the phone shows that the headset's app is too old.

`k` is still 16 characters from `a-z0-9`: 36^16, about 2^82. The phone keeps
it with its pairing ("Keeping a pairing") and makes a new one only when it
pairs afresh: no saved pairing, or the person chose to start over.

### Keys and the cipher

The cipher is XChaCha20-Poly1305: a 24-byte nonce, a 16-byte tag. The core
takes it from Monocypher, one C file, public domain or BSD, built into the
core so every platform has the same code. Measured (2026-12-15, Monocypher
4.0.2, `-O2`): a 50 kB frame, the size of one at 12 Mbit/s and 30 a second,
takes 0.16 ms to encrypt on the Quest 3 (charging) and 0.10 ms on the Mac,
and as long to open: under 1% of one core. Not measured on the iPhone.

Three keys of 32 bytes are made from `k` with keyed BLAKE2b, one for each
direction of use, so no two senders ever share a key and a nonce:

| Key | Label hashed with `k` |
|---|---|
| Control, headset to phone | `onlooker 1 control headset` |
| Control, phone to headset | `onlooker 1 control phone` |
| Video channel | `onlooker 1 video` |

### Control datagram

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | The characters `OLC1` |
| 4 | 24 | Nonce, random for each datagram |
| 28 | 8 + 8 + n | Encrypted: `sid`, `count`, then the message, the JSON object of version 0 |
| 44 + n | 16 | Tag |

60 bytes more than version 0: at 60 poses a second, 3.6 kB a second.

`sid` and `count` are 8 bytes each, little-endian, before the JSON:

- `sid`: a random 64-bit number that the sender picks when its link
  starts. A new `sid` from the peer means the peer's app started again.
- `count`: from 0, up by one for each datagram the sender sends. The
  receiver drops a datagram whose `count`, for that `sid`, it has seen
  already or that is more than 64 behind the highest. A recorded datagram
  sent again is dropped, and so is one from a `sid` the receiver has left
  for a newer one.

A datagram that starts with `{` is version 0. A version 1 side does not act
on it, and shows that the other app is too old.

### Video channel

The headset connects as before. Then:

| Size | Field |
|---|---|
| 4 | The characters `OLS1`, in the clear |
| 16 | A random nonce prefix for this connection, in the clear |

and after that one record for each packet of version 0:

| Size | Field |
|---|---|
| 4 | Length of what follows, without the tag, little-endian, in the clear |
| n | The version 0 packet, header and payload, encrypted |
| 16 | Tag |

A record's nonce is the connection's prefix followed by the record's
number, from 0, in 8 bytes little-endian. Neither is sent. The phone closes
the connection when a record does not open, and takes the video channel
only from the address that sent the last `hello` it could open. The
headset connects only once the phone's `info` has come.

### Version

`hello` and `info` carry `v: 1`. Since a version 0 side cannot open a
version 1 message, the version is checked by the shape of what arrives (a
`{`, or `OLC1`), and `v` is for later versions.

### Keeping a pairing

What each side keeps, written when the alignment locks or locks again, and
read when the app starts:

| Side | Keeps |
|---|---|
| Phone | `k`. Once a headset has lined up with its world (`pw` equal to its `w`): its ARKit map, saved every 5 s while tracking is normal (the last one that saved, when a save fails), and that `w` |
| Headset | `k`; the phone's address and port; its room anchor's id; the alignment, in the anchor's frame; the `w` it was made with |

The headset writes its part when the anchor is saved and at every lock,
as the core's pairing record (`onlooker_pairing_record_write`, a JSON
object with `"record":"onlooker pairing","v":1`) after the anchor's id,
in one file in the app's own storage. The phone writes `pairing.json`
(`k` and `w`) and `world.map` in its Application Support folder. `w` is
written only together with its map, and only for a world a headset has
lined up with: a map by itself is not a pairing (until 2026-12-15 any map
was kept, and a phone that had never been paired came back to a loading
mark and no code). A new world clears `w` in `pairing.json` at once, so an
old map is never read with a new `w`.

`w` is a random 64-bit number, as 16 hex characters, new whenever the phone
starts a fresh map. The phone sends it in `info`. The headset uses its
saved alignment only for the same `w`; another `w` means the phone's world
is not the one the alignment was made in, and the headset waits for a scan.

**The phone's app starts again.** It reads its pairing and starts ARKit
with the saved map. Until ARKit has found its place its poses carry
`s: 1`, which the headset does not use. Found is ARKit's own word:
tracking `normal` (Apple, `initialWorldMap`: "If successful, the tracking
state becomes normal after a short time"; on the phone, 2026-12-15, 1.96
to 2.91 s after the start in the four runs that found it, by the rule each
build had). Until 2026-12-15 the map also had to be `mapped`, which nothing
had measured a need for. Not measured: how far the pose is off in the
first seconds after (spike 6: 3 to 4.5 cm at first, within 1 cm 5 s
later). A map that cannot be read is a new world: a new `w`, and the code.

**The phone's app comes back from the background.** iOS stops the camera
of an app that is not in front. The app asks ARKit to find its place again
(`sessionShouldAttemptRelocalization`), which is the same search as after
a restart, in the same world. Without that, ARKit tries for a few seconds
and then starts a new world by itself, and nothing tells the app (Apple's
page for that call); the `w` would then name a world that is gone. Built
2026-12-15. On the phone that day, two times in the background of 3.0 and
3.3 s: ARKit did not look for its place at all (`limited.initializing`,
then `normal` 1.2 s after the return), the world held, and the pictures
were back 1.4 s after the return, both times. A longer time in the
background, where ARKit does look for its place, is not yet run.

**A search that does not end.** ARKit never says it has failed: it stays
`relocalizing` "indefinitely" (Apple). No timer ends it here either. The
screen shows the loading mark and a "Pair again" button for as long as it
goes on; the button gives the map up for a new world with a new `w`, and
the code shows. The headset can pair only with poses tracked normally, so
the old world cannot be kept while pairing again.

A new world is made in three cases only, and in one place in the app:
`hello` with `reset: true`, "Pair again" while finding the room, and a kept
map that cannot be read.

### What the phone shows

One stage at a time, worked out from facts, in the core
(`onlooker_phone_stage_of`), so that every phone app shows the same. No
timer is among the facts. The first row that fits is the stage:

| Stage | When | The phone shows |
|---|---|---|
| Code | No headset has lined up with the phone's world: no `pw` equal to its `w` has been heard for it, in this run or a kept one | The code |
| Finding the room | The phone's tracker is looking for its place in a map it had (a restart, or back from the background) | The camera, a loading mark, "Pair again" |
| Not lined up | A headset is there (it said hello, and has not gone quiet or said `bye`), its pings say where its pairing stands, and its `pw` is not the phone's `w` | The camera, and a banner that offers to pair again. The code only when the person asks |
| Receiving | Its pictures are arriving | The pictures |
| Headset away | No headset has said hello in this run; or it went quiet (`kPhoneLostAfter`) or said `bye`; or its `dr` is 0 | The camera, and a banner that says so |
| Connecting | The headset is there, drawing and lined up (or has not said yet), and no picture has come | The camera, a loading mark |

Pictures arriving come before "Headset away" because they are a fact and
`dr` is only what the headset said.

The phone's record that a headset has lined up is set when a ping carries
`pw` equal to the phone's `w`, and dropped with the world, or by a `bye`
with `forget`. The pictures stopping does not drop it, and neither does a
headset that is away: the code never comes back by itself once a headset
has lined up.

Until 2026-12-15 the phone went by flags and, before that, by three
timers, all wrong on the devices: settled 3 s after `normal`; a fresh map
10 s after the start, which counted time the app spent in the background
without its camera and threw a good pairing away; the code 15 s after the
start without pictures, shown to a phone whose headset was only off the
wearer's head. The flags that replaced them took a kept map for a pairing
and a silent headset for a locked one (docs/bugs/step7-coming-back.md).

**The headset's app starts again.** It reads its pairing, loads its anchor
(spike 6: 0.1 s), and calls the phone's saved address with `hello`, without
`reset`. The phone opens it with `k` and answers with `info`; with the same
`w` the alignment is used at once. If the anchor does not load, the headset
drops its pairing, says so with `bye` and `forget: true`, and waits for a
scan as at first pairing; the phone then shows the code.

`hello` with `reset: true` still means a fresh pairing: the phone starts a
fresh map with a new `w`.

### Losing the link

| Side | Lost when | Then | Back when |
|---|---|---|---|
| Headset | Nothing from the phone for 2 s (it sends 60 poses a second) | Closes the video channel; keeps the alignment; sends `hello` every 0.5 s | A message from the phone opens |
| Phone | No `ping` for 3 s (they come every second) | Says so in its log, and shows "Headset away" over the camera ("What the phone shows") | A `hello` or `ping` opens |

Both are proposed and named constants in the core (`kHeadsetLostAfter`,
`kPhoneLostAfter`). Both go in the logs. They say when a peer is gone,
which is a fact about the link; they do not choose between screens that
mean different things.

The headset does not find a phone whose address has changed; that takes a
new scan. Discovery on the network is left for later.

### Ending

`bye`, either way, sent three times at once, since a datagram can be lost
(`kByeRepeats`). `forget: true` when the sender drops the pairing: the
other side deletes its saved pairing too. Without it, the other side
treats the sender as lost at once, without waiting. The phone sends `bye`
when its session stops; the headset when its app quits. The headset sends
`forget: true` when it drops its pairing: its kept room anchor did not
come back, or it read another phone's code. A phone that is not running
then does not hear it, and shows "Headset away" at its next start, where
the person can pair again. The phone has no "start over" yet and sends
`forget: true` never.

### What a second phone can do

Nothing: it does not have `k`. Its datagrams do not open, the headset
connects to the paired phone's address only, and the video does not open
without `k`. A second phone can still be paired by showing its code to the
wearer, as today: that is the wearer's choice, and it replaces the first.
Several phones at once is planned, not in version 1 (PLAN.md, phase 2,
item 6).

What is still open: `k` is on the phone's screen while the code shows, so
someone who photographs it has the key. There is no forward secrecy: a
recording of a take can be opened later by anyone who has `k`.

## What version 0 leaves out

Needed before a release. Each is a change to this page first, then code.

| Missing | Proposal for version 1 |
|---|---|
| Version | Version 1, above. Was: `hello` carries `v: 1`; `info` answers with the versions the phone speaks. A side that does not understand the other says so on screen |
| Key | Version 1, above. Was: `hello` carries the `k` from the QR. The phone ignores a `hello` with the wrong key and accepts video only from the address that sent the right one |
| Losing the link | Version 1, above. Was: neither side notices a dead peer. Add a timeout on poses and pongs, a state both show, and reconnection with the same key without a new scan. Done so far (2026-12-13): the phone's app makes a new key each time it starts, and the headset treats a code with a new key as a fresh pairing, even from the same address. Before, a restarted phone app was never heard from again: the headset ignored its code and sent no hello, and the phone sends poses only to a headset that has said hello |
| Ending | Version 1, above. Was: no goodbye. Add a `bye`, and close video cleanly |
| Picture settings | The headset picks size, rate and codec on its own. Let the phone state what it wants in `info` and the headset confirm in the stream settings |
| Where the code sits | `info` carries `lever`, the code's position in the camera's frame, but not its rotation; the headset assumes the upright code described under "Coordinates". Add the rotation to `info` as a quaternion next to `lever`, so a phone with another camera frame or another drawing can say so. Absent means the upright code. The core already takes it (`onlooker_aligner_set_qr_in_camera`) |
| Depth | A third part of the frame for depth, so the phone can draw the wearer in front of content. Layout not designed yet |
| Privacy | Version 1, above: encrypted (the user's decision, 2026-12-15). Was: everything in the clear |
| IPv6 | Only IPv4 addresses are handled |

Keep version 0 working while the new parts are built: each new part can then
be tested against the spike 5 app on the other device. Add the key check and
the version field once both new parts exist.
