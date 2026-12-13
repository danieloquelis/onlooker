#include "picture.hpp"

namespace onlooker {

bool picture_correction(double fx, double fy, double cx, double cy, Quat drawn, Quat image, double out[9]) {
    // A direction in the drawn camera, seen from the image's camera.
    Quat turn = inverse(image) * drawn;
    Vec3 columns[3] = {turn * Vec3{1, 0, 0}, turn * Vec3{0, 1, 0}, turn * Vec3{0, 0, 1}};
    // The picture's centre line must still point into the image's half of
    // the world.
    if (columns[2].z <= 0) return false;
    double r[3][3];
    for (int c = 0; c < 3; c++) {
        r[0][c] = columns[c].x;
        r[1][c] = columns[c].y;
        r[2][c] = columns[c].z;
    }
    // A pixel to a direction and back. With the camera looking along -z and
    // v counting down:
    //   direction = ((u - cx) / fx, -(v - cy) / fy, -1)
    //   (u, v, 1) * depth = k * direction, k = [fx 0 -cx; 0 -fy -cy; 0 0 -1]
    double k[3][3] = {{fx, 0, -cx}, {0, -fy, -cy}, {0, 0, -1}};
    double k_inverse[3][3] = {{1 / fx, 0, -cx / fx}, {0, -1 / fy, cy / fy}, {0, 0, -1}};
    double rk[3][3];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            rk[i][j] = 0;
            for (int n = 0; n < 3; n++) rk[i][j] += r[i][n] * k_inverse[n][j];
        }
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            double sum = 0;
            for (int n = 0; n < 3; n++) sum += k[i][n] * rk[n][j];
            out[i * 3 + j] = sum;
        }
    return true;
}

}  // namespace onlooker
