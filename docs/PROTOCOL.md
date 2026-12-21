# Onlooker protocol

What the headset and the phone say to each other.

Protocol version 2. This page describes the messages on the two channels
first, then what is wrapped around them: the key and the cipher, keeping a
pairing across restarts, losing the link and ending ("Version 2"). Fields that ask for something extra (sound, distances, `noh`) are
acted on only for a side that asks, and a side ignores fields it does not
know.

The core is the truth for any detail this page leaves out. The two
stand-ins are test tools built on the core's link, so their messages and
timers are the core's. They leave out what a test does not need: the
stand-in phone sends 30 poses a second, every one a key pose, with a fixed
epoch, and never resets its tracking; the stand-in headset plays a
recorded stream, one packet for each picture the core asks for from
made-up frames at 72 a second, and never pairs again.

| Side | File |
|---|---|
| Both, the messages and the link | `core/src/protocol.cpp`, `core/src/link/` |
| Phone, video in | `core/src/video/apple/videotoolbox_decoder.cpp`, `core/src/video/android/mediacodec_decoder.cpp` |
| Headset, video out | `core/src/video/android/mediacodec_encoder.cpp`, `plugins/unity/Runtime/Resources/OnlookerPack.shader` |
| Stand-in phone | `core/tools/fake_phone.cpp` |
| Stand-in headset | `core/tools/fake_headset.cpp` |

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
| `k` | A random key of 16 characters from `a-z0-9`, kept with the pairing ("Keeping a pairing") |
| `s` | The printed width of the code in millimetres, 50 |

The code must be drawn at exactly the size `s` states, measured across the
code itself, without the quiet zone. The headset drops every reading whose
measured width differs from `s` by more than 3%: such readings are at the
wrong distance. Error correction level M.

The phone redraws the code when its address changes.

## Control channel

Each UDP datagram is one JSON object in UTF-8. The field `t` names the message.
Unknown fields must be ignored. Unknown messages must be ignored.

### Headset to phone

| `t` | Fields | When |
|---|---|---|
| `hello` | `reset` (bool, optional) | First message after reading the QR, with `reset: true`. Repeated without `reset` every 0.5 s until an `info` with both `lever` and `intr` has arrived |
| `ping` | `id` (int), `ts` (number: headset clock, seconds), `pa` (int, optional), `pn` (int, optional), `pw` (string, optional), `dr` (int, optional) | Every 0.2 s for the first 25, then every second, and at once when `pa`, `pn`, `pw` or `dr` changes |
| `bye` | `forget` (bool, optional) | The headset's app is closing ("Ending") |

`hello` also carries `v: 2`, and its first one has no `reset` when the
headset comes back to a kept pairing ("Keeping a pairing").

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
knows nothing of the pairing. When `pn` goes up while the phone shows the
code again, it closes the code, which also stops the headset from seeing
it and starting another pairing.

Two more, so that the phone goes by what the headset says and never by a
guess ("What the phone shows"):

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
silence for "locked".

### Phone to headset

| `t` | Fields | When |
|---|---|---|
| `info` | `model` (string), `qrMM` (number), `lever` (3 numbers), `intr` (6 numbers, absent until the first camera frame), `snd`, `dep`, `noh`, `wr` (ints, each may be absent), `pt` | Answer to each `hello`. Also by itself when what it says has changed: at once, and again after each of the next 3 `ping`s, since a datagram can be lost |
| `pong` | `id`, `ts` (both copied from the `ping`), `pt` | Answer to each `ping` |
| `pose` | `pt`, `p` (3 numbers), `q` (4 numbers), `s` (int), `e` (int), `k` (int) | Every camera frame: 60 a second, or 30 when the phone slows its camera |
| `bye` | `forget` (bool, optional) | The phone's session is stopping ("Ending") |

`pt` is always the phone's clock in seconds. `pose`, `pong` and `info` must
all use that one clock, or the offset the headset works out means nothing.
The clock must run steadily, and it must not go back when the phone's app
starts again: a headset whose app was left running holds the time of the
last picture it drew, and draws none for a time before it. The iPhone app
sets its clock from the date once, at its start, and counts on from there;
its camera frames' times are put on that clock too. It never sends the
phone's own uptime. In `pose` `pt` is the timestamp of the camera frame the
pose belongs to, sent with five decimals.

`info`:

- `model`: the hardware name, for example `iPhone16,1`.
- `qrMM`: the code's width in millimetres, the same value as `s` in the QR.
- `lever`: from the lens of the back camera to the centre of the QR on the
  screen, in millimetres, in the phone camera's frame (below). The phone's
  tracking reports the lens; the headset sees the QR. The value depends on
  the phone model. For the iPhone 15 Pro: `[39.9, -21.1, 8.25]`.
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
- `wr`: 1 if the phone takes wearer packets on the video channel ("The
  wearer's place"). Absent or 0: it does not, and the headset sends none.
  A phone that does not know the packet would close the connection on the
  first one. The headset goes by the newest `info`, as with `snd`.
- `v`: 2, the protocol version.
- `w`: the phone's world id, 16 hex characters ("Keeping a pairing").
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
  when the phone slows its camera to 30 (a hot iPhone does). The headset
  renders the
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
rotation. The protocol has no field for it yet ("Open", at the end of this page).

### Clocks

The two clocks are unrelated. The headset estimates the difference from the
pings:

```
round trip = arrival time of the pong - ts
offset     = pt - (ts + arrival time) / 2          (phone time minus headset time)
```

It uses the offset of the quickest of the last 30 round trips. The clocks
drift apart, which is why old pings are forgotten.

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
| 4 | 1 | Kind: 0 stream settings, 1 key frame, 2 other frame, 3 sound, 4 the wearer's place |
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

A wearer packet (kind 4) has the same 24 bytes. Bytes 5 to 11 are 0, the
payload length is 12, and the timestamp is that of the picture it goes
with. Its payload is three 32-bit floats, little-endian: x, y and z. See
"The wearer's place".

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
`pt`: 6.9 ms at 72 frames a second. The headset sends one picture for each key
image and never two for the same one.

The key image's time is not known when its picture is drawn: the phone's
camera hands an image over some tens of milliseconds after taking it. The headset works
out the key images' rhythm from the key poses it has, and looks ahead.

The pose age says which of the phone's poses the picture was drawn from:
that pose's `pt` is the timestamp minus the age. It is the newest pose the
headset had, and it need not be a key pose. The phone knows how its camera was turned
then and how it is turned in the key image, and moves the picture by the
difference before drawing it. An age of 0 means the headset does not say:
the picture was drawn from the pose taken at the timestamp, and is drawn
as it is. The longest age the field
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
second on the Quest 3 with Unity, 47 packets a second. Nothing is compressed: at that rate two channels are
0.77 Mbit/s beside the picture's 12.

A sound packet's timestamp is the moment its first sample is played, in
the phone's clock, the same clock a frame's timestamp is in. So a sound and
the picture of what made it lie as far apart in the recording as they did
for the wearer. The headset knows the moment it hands the sample to its
sound engine, and adds how long the engine, the system and the speakers
take after that (DESIGN.md, "Sound"). This matters most when the phone also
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
  width only. The package sends 1440 by 1080.
- Colour is multiplied by alpha (premultiplied), encoded with the sRGB curve,
  BT.709, video range (16 to 235).
- Alpha is a plain number from 0 to 1 written as brightness in video range.
  Its colour-difference values are neutral (128).
- The compositor works in linear light:
  `result = colour + camera * (1 - alpha)`.

Encoder settings: constant bit rate 12 Mbit/s, 30 frames a second, key
frame every second, no B-frames, real-time priority.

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
  drawn on it.)
- How: video levels 16 to 240 laid evenly over 0 to 5 m, so one level is
  2.2 cm. 240 is 5 m, farther, or no distance: nothing solid drawn there.
- The phone takes a level within 4 of 240 as far: the encoder moves a
  level by 1 where the content is smooth and by more at edges.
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

### The wearer's place

A phone with no depth sensor can find the people in its camera image, but
not how far they are, so it cannot tell which content they stand in front
of ("Distances"). The headset knows where its wearer is. So it says, to a
phone whose `info` has `wr: 1`.

One wearer packet goes with each picture, and carries that picture's
timestamp. Its three numbers are where the wearer's head is at that moment:
the point midway between the eyes, in the frame of the phone's camera
("Coordinates"), in metres. The lens looks along -z, so a wearer in front
of the phone has a negative z, and -z is the head's distance measured as
the content's distances are: along the way the lens looks.

The headset works the place out as it draws the picture, from the same
pose of the phone, and sends it at once. The picture then goes through the
encoder, so the wearer packet is on the connection before its picture. The
phone keeps the newest places and gives each picture the one with its
timestamp: equal to within a microsecond, as the picture's own comes back
from the encoder ("The timestamp and the pose age"). A picture with no
place has none; the phone does not take another picture's.

A packet may be lost: the headset leaves one out when there is no room.

## Version 2

What is wrapped around the messages above:

1. Every message and every video packet is encrypted and signed with keys
   made from the QR's `k`. A message that does not open is dropped.
2. Each side keeps its pairing when its app is killed, and comes back
   without a scan.
3. Each side notices a peer that has gone quiet, says so, and the headset
   keeps calling until the phone answers.
4. A side that closes on purpose says `bye`.

### The QR

The pairing QR, plus `v=2`.

`k` is 16 characters from `a-z0-9`: 36^16, about 2^82. The phone keeps it
with its pairing ("Keeping a pairing") and makes a new one only when it
pairs afresh: no saved pairing, or the person chose to start over.

### Keys and the cipher

Two standard pieces, and nothing else:

- **The cipher** is ChaCha20-Poly1305 as in RFC 8439: a 32-byte key, a
  12-byte nonce, a 16-byte tag, and bytes that are signed without being
  encrypted.
- **Keys** are made with HKDF as in RFC 5869, with SHA-512.

Both are in every system's own encryption library. What this page says
around them (which keys, which nonces, the framing, the check for repeats)
is the core's, the same code on every device. The cipher itself is three
functions that a link is made with (`onlooker_cipher` in the core's
header: seal, open, make a key):

| Where | The cipher's code |
|---|---|
| The core's own, used unless another is handed in | Monocypher 4.0.2 (`core/third_party/monocypher`), public domain or BSD, built into the core |
| The iPhone app | Apple's CryptoKit. Its core is built without Monocypher (`ONLOOKER_BUILTIN_CIPHER` off), so the app holds no encryption code of its own |

The core's tests check its own cipher against the two standards' examples,
and the iPhone package's tests check that each of the two opens what the
other sealed.

Every key is 32 bytes from HKDF with `k` as the input key, the 10
characters `onlooker 2` as the salt, and an `info` that says what the key
is for. No two senders share a key:

| Key | `info` |
|---|---|
| Control, headset to phone | `control headset` |
| Control, phone to headset | `control phone` |
| One video connection | `video`, then that connection's 16 random bytes ("Video channel", below) |

### Control datagram

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | The characters `OLC2`. Signed with the rest, not encrypted |
| 4 | 12 | Nonce, random for each datagram |
| 16 | 8 + 8 + n | Encrypted: `sid`, `count`, then the message, the JSON object described above |
| 32 + n | 16 | Tag |

48 bytes more than the plain message: at 60 poses a second, 2.9 kB a second.

A nonce must not come twice under one key, and a datagram has no place to
keep a count that survives the app starting again, so the nonce is 96
random bits. The chance that any two of n datagrams share one is about
n² / 2^97. A side sends about 62 datagrams a second: a year without a
pause is 2 · 10^9 datagrams, and a chance of about 2 in 10^11. A `k` lasts
as long as its pairing.

`sid` and `count` are 8 bytes each, little-endian, before the JSON:

- `sid`: a random 64-bit number that the sender picks when its link
  starts. A new `sid` from the peer means the peer's app started again.
- `count`: from 0, up by one for each datagram the sender sends. The
  receiver drops a datagram whose `count`, for that `sid`, it has seen
  already or that is more than 64 behind the highest. A recorded datagram
  sent again is dropped, and so is one from a `sid` the receiver has left
  for a newer one.

### Video channel

The headset connects as described under "Video channel" above. Then:

| Size | Field |
|---|---|
| 4 | The characters `OLS2`, in the clear |
| 16 | Random bytes, new for this connection, in the clear |

and after that one record for each packet described above:

| Size | Field |
|---|---|
| 4 | Length of what follows, without the tag, little-endian. Signed with the record, not encrypted |
| n | The packet, header and payload, encrypted |
| 16 | Tag |

Each connection has a key of its own, made from `k` and the connection's
16 random bytes (the table of keys, above). A record's nonce is its number
in the connection, from 0, in 8 bytes little-endian, then 4 zero bytes. It
is not sent. Since no two connections share a key, a number never comes
twice under one. A record that is out of its place, cut short or from
another connection does not open.

The phone closes the connection when a record does not open, and takes the
video channel only from the address that sent the last `hello` it could
open. The headset connects only once the phone's `info` has come.

### Version

`hello` and `info` carry `v: 2`, and the QR carries `v=2`. A side cannot
open a message of another version, so the version is told by the shape of
what arrives: a datagram that starts with `{` (version 0, in the clear) or
with `OLC1` (version 1) comes from an app that is too old. A side does not
act on it, and counts it (`oldVersion` in the phone's take log).

Such a headset goes on calling, since nothing answers it. While its
datagrams come, the phone's link says so (`old_headset` in its state), and
stops saying so once none has come for the lost time (`kPhoneLostAfter`,
"Losing the link"). The phone shows it ("What the phone shows").

### Keeping a pairing

What each side keeps, written when the alignment locks or locks again, and
read when the app starts:

| Side | Keeps |
|---|---|
| Phone | `k`. Once a headset has lined up with its world (`pw` equal to its `w`): its ARKit map, saved every 5 s while tracking is normal (the last one that saved, when a save fails), and that `w` |
| Headset | `k`; the phone's address and port; its room anchor's id; the alignment, in the anchor's frame; the `w` it was made with |

The headset writes its part when the anchor is saved and at every lock,
as the core's pairing record (`onlooker_pairing_record_write`, a JSON
object with `"record":"onlooker pairing","v":1`, the record's own version) after the anchor's id,
in one file in the app's own storage. The phone writes `pairing.json`
(`k` and `w`) and `world.map` in its Application Support folder. `w` is
written only together with its map, and only for a world a headset has
lined up with: a map by itself is not a pairing. A new world clears `w` in `pairing.json` at once, so an
old map is never read with a new `w`.

`w` is a random 64-bit number, as 16 hex characters, new whenever the phone
starts a fresh map. The phone sends it in `info`. The headset uses its
saved alignment only for the same `w`; another `w` means the phone's world
is not the one the alignment was made in, and the headset waits for a scan.

**The phone's app starts again.** It reads its pairing and starts ARKit
with the saved map. Until ARKit has found its place its poses carry
`s: 1`, which the headset does not use. Found is ARKit's own word:
tracking `normal` (Apple, `initialWorldMap`: "If successful, the tracking
state becomes normal after a short time"). A map that cannot be read is a new world: a new `w`, and the code.

**The phone's app comes back from the background.** iOS stops the camera
of an app that is not in front. The app asks ARKit to find its place again
(`sessionShouldAttemptRelocalization`), which is the same search as after
a restart, in the same world. Without that, ARKit tries for a few seconds
and then starts a new world by itself, and nothing tells the app (Apple's
page for that call); the `w` would then name a world that is gone.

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

Over any stage, the code included: while a headset of an older version is
calling ("Version"), the phone says that the headset needs an update, in
place of any other banner. Nothing else can work with that headset, and
showing it the code again would not help.

The phone's record that a headset has lined up is set when a ping carries
`pw` equal to the phone's `w`, and dropped with the world, or by a `bye`
with `forget`. The pictures stopping does not drop it, and neither does a
headset that is away: the code never comes back by itself once a headset
has lined up.

**The headset's app starts again.** It reads its pairing, loads its anchor,
and calls the phone's saved address with `hello`, without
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

Both are named constants in the core (`kHeadsetLostAfter`,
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
wearer: that is the wearer's choice, and it replaces the first. Several
phones at once is on the roadmap (ROADMAP.md).

What is still open: `k` is on the phone's screen while the code shows, so
someone who photographs it has the key. There is no forward secrecy: a
recording of a take can be opened later by anyone who has `k`.

## Open

Each is a change to this page first, then code.

| What | Proposal |
|---|---|
| Picture settings | The headset picks size, rate and codec on its own. Let the phone state what it wants in `info` and the headset confirm in the stream settings |
| Where the code sits | `info` carries `lever`, the code's position in the camera's frame, but not its rotation; the headset assumes the upright code described under "Coordinates". Add the rotation to `info` as a quaternion next to `lever`, so a phone with another camera frame or another drawing can say so. Absent means the upright code. The core already takes it (`onlooker_aligner_set_qr_in_camera`) |
| More of the wearer | A wearer packet says where the head is, and the phone takes the whole person to be that far. A hand held out towards the phone is nearer. Add the wrists as more points in the same packet |
| IPv6 | Only IPv4 addresses are handled |
| Finding a phone whose address changed | Takes a new scan; discovery on the network is not designed |
