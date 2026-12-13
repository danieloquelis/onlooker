// Laying a picture over a camera image taken from a slightly different
// rotation than the picture was drawn from.
//
// The headset draws each picture from the phone's newest pose, which is
// some 90 ms older than the moment the picture stands for (DESIGN.md, "How
// one frame travels"). A phone on a tripod has not moved in that time. A
// phone in a hand has turned by half a degree or so, which would shift
// everything in the picture by a centimetre for each metre of distance. The
// phone knows both rotations, and a camera that only turns sees the same
// picture moved by a plain projective map, whatever the depth of what is in
// it. This gives that map.
#pragma once

#include "maths.hpp"

namespace onlooker {

// The matrix, row by row, that takes a pixel (u, v, 1) of a picture drawn
// with the camera at rotation `drawn` to where it belongs in the image of
// the same camera at rotation `image`. Pixels count from the top left, v
// down; the lens is fx, fy, cx, cy in those pixels; the camera looks along
// -z with x to its right and y up. False if the turn between the two is a
// quarter turn or more: the picture's centre would leave the image's side.
bool picture_correction(double fx, double fy, double cx, double cy, Quat drawn, Quat image, double out[9]);

}  // namespace onlooker
