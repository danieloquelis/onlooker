#include "alignment.hpp"

#include <algorithm>
#include <cfloat>
#include <functional>

#include "tuning.hpp"

namespace onlooker {

using namespace tuning;

bool fit_once(const std::vector<Point>& points, double scale, PositionFit& fit) {
    fit = PositionFit{};
    fit.alignment.scale = scale;
    if (points.empty()) return false;

    Vec3 pm, hm;
    for (const Point& pt : points) {
        pm += pt.phone;
        hm += pt.headset;
    }
    pm = pm / static_cast<double>(points.size());
    hm = hm / static_cast<double>(points.size());

    double sin = 0, cos = 0, up = 0, size = 0, xx = 0, zz = 0, xz = 0, reach = 0;
    for (const Point& pt : points) {
        Vec3 p = pt.phone - pm;
        Vec3 q = pt.headset - hm;
        sin += q.x * p.z - q.z * p.x;
        cos += q.x * p.x + q.z * p.z;
        up += q.y * p.y;
        size += squared_length(p);
        xx += q.x * q.x;
        zz += q.z * q.z;
        xz += q.x * q.z;
        reach = std::max(reach, length(q) * 2);
    }

    // How far the points reach along the level direction they spread most in.
    double along = 0.5 * std::atan2(2 * xz, xx - zz);
    double ax = std::cos(along), az = std::sin(along);
    double low = DBL_MAX, high = -DBL_MAX;
    for (const Point& pt : points) {
        double d = (pt.headset.x - hm.x) * ax + (pt.headset.z - hm.z) * az;
        low = std::min(low, d);
        high = std::max(high, d);
    }
    fit.span = high - low;
    if (fit.span < kMinSpread) return false;

    Alignment& a = fit.alignment;
    a.heading = std::atan2(sin, cos);
    if (reach >= kScaleSpan && size > 0) {
        double fitted = (std::sqrt(sin * sin + cos * cos) + up) / size;
        if (fitted > kMinScale && fitted < kMaxScale) a.scale = fitted;
    }
    a.offset = hm - turn(a.heading) * (a.scale * pm);

    double sum = 0;
    for (const Point& pt : points) sum += squared_length(a.apply(pt.phone) - pt.headset);
    fit.error = std::sqrt(sum / static_cast<double>(points.size()));
    return true;
}

bool fit_positions(const std::vector<Point>& points, double scale, PositionFit& fit, int& used) {
    std::vector<Point> use = points;
    for (int pass = 0; pass < kOutlierPasses; pass++) {
        if (!fit_once(use, scale, fit)) {
            used = static_cast<int>(use.size());
            return false;
        }
        // Residuals over all points, so a point dropped once can come back.
        std::vector<double> residuals;
        residuals.reserve(points.size());
        for (const Point& pt : points) residuals.push_back(length(fit.alignment.apply(pt.phone) - pt.headset));
        std::vector<double> sorted = residuals;
        std::sort(sorted.begin(), sorted.end());
        double limit = std::max(kOutlierFloor, kOutlierFactor * sorted[sorted.size() / 4]);
        std::vector<Point> kept;
        for (size_t i = 0; i < points.size(); i++)
            if (residuals[i] <= limit) kept.push_back(points[i]);
        if (kept.size() == use.size() || static_cast<int>(kept.size()) < kQuickPoints) break;
        use = kept;
    }
    used = static_cast<int>(use.size());
    return true;
}

bool reading_heading(Quat qr, Quat phone, Quat code_in_camera, double max_tilt, double& degrees) {
    // Should be a pure turn about the vertical.
    Quat m = qr * inverse(code_in_camera) * inverse(phone);
    if (angle_between(m * Vec3{0, 1, 0}, Vec3{0, 1, 0}) > max_tilt) return false;
    Vec3 v = m * Vec3{1, 0, 0};
    degrees = std::atan2(-v.z, v.x) * kDegrees;
    return true;
}

void middle_angle(const std::vector<double>& degrees, double& middle, double& scatter) {
    std::vector<double> d;
    d.reserve(degrees.size());
    for (double a : degrees) d.push_back(delta_angle(degrees[0], a));
    // Largest first. Sorting smallest first with headings of the opposite
    // sign (Unity's left-handed convention, as the recorded sessions are)
    // picks the same readings.
    std::sort(d.begin(), d.end(), std::greater<double>());
    size_t n = d.size();
    middle = degrees[0] + d[n / 2];
    scatter = d[n / 10] - d[n * 9 / 10];
}

void offset_for(const std::vector<Point>& points, double heading, double scale,
                Vec3& offset, double& error, int& kept) {
    Quat t = turn(heading);
    std::vector<Vec3> offsets;
    offsets.reserve(points.size());
    for (const Point& pt : points) offsets.push_back(pt.headset - t * (scale * pt.phone));

    Vec3 mean;
    for (Vec3 o : offsets) mean += o;
    mean = mean / static_cast<double>(offsets.size());

    std::vector<double> miss;
    miss.reserve(offsets.size());
    for (Vec3 o : offsets) miss.push_back(length(o - mean));
    std::vector<double> sorted = miss;
    std::sort(sorted.begin(), sorted.end());
    double limit = std::max(kOutlierFloor, kOutlierFactor * sorted[sorted.size() / 4]);

    Vec3 sum;
    kept = 0;
    for (size_t i = 0; i < offsets.size(); i++) {
        if (miss[i] > limit) continue;
        sum += offsets[i];
        kept++;
    }
    offset = sum / static_cast<double>(kept);
    double squares = 0;
    for (size_t i = 0; i < offsets.size(); i++)
        if (miss[i] <= limit) squares += squared_length(offsets[i] - offset);
    error = std::sqrt(squares / kept);
}

Vec3 mean_offset(const std::vector<Point>& points, double heading, double scale) {
    Quat t = turn(heading);
    Vec3 sum;
    for (const Point& pt : points) sum += pt.headset - t * (scale * pt.phone);
    return sum / static_cast<double>(points.size());
}

}  // namespace onlooker
