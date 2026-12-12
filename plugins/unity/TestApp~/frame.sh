#!/bin/sh
# One frame of a stream the stand-in phone saved (onlooker_fake_phone --save),
# as pictures, to look at what the package sent.
#
#   frame.sh <stream.olv> <out prefix> [frame number, default 60]
#
# Writes <prefix>-full.png (the frame as sent: colour above, alpha as
# brightness below), <prefix>-colour.png and <prefix>-alpha.png. Needs
# ffmpeg. The stream is packets with a 24-byte header each (PROTOCOL.md);
# the header's bytes 12 to 15 are the payload's size.
set -e
olv=$1; out=$2; n=${3:-60}
python3 -I - "$olv" "$out.hevc" <<'PY'
import struct, sys
d = open(sys.argv[1], "rb").read()
out = open(sys.argv[2], "wb")
i = n = 0
while i + 24 <= len(d):
    assert d[i:i+4] == b"OLV1", f"no packet header at byte {i}"
    size = struct.unpack("<I", d[i+12:i+16])[0]
    out.write(d[i+24:i+24+size])
    i += 24 + size
    n += 1
print(n, "packets")
PY
ffmpeg -loglevel error -y -i "$out.hevc" -vf "select=eq(n\,$n)" -frames:v 1 "$out-full.png"
ffmpeg -loglevel error -y -i "$out-full.png" -vf "crop=iw:ih/2:0:0" "$out-colour.png"
ffmpeg -loglevel error -y -i "$out-full.png" -vf "crop=iw:ih/2:0:ih/2,format=gray" "$out-alpha.png"
rm "$out.hevc"
