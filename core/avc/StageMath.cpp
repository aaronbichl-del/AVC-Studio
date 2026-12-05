// SPDX-License-Identifier: AGPL-3.0-or-later
#include "StageMath.h"

#include <algorithm>
#include <cmath>

namespace avc
{
std::array<double, 4> quadProjectiveWeights (const std::array<double, 8>& c)
{
    // Schnittpunkt der Diagonalen 0–2 und 1–3
    const double x0 = c[0], y0 = c[1], x1 = c[2], y1 = c[3], x2 = c[4], y2 = c[5], x3 = c[6], y3 = c[7];
    const double ax = x2 - x0, ay = y2 - y0, bx = x3 - x1, by = y3 - y1;
    const double den = ax * by - ay * bx;
    if (std::abs (den) < 1e-12) return { 1, 1, 1, 1 };
    const double s = ((x1 - x0) * by - (y1 - y0) * bx) / den; // auf Diagonale 0–2
    const double t = ((x1 - x0) * ay - (y1 - y0) * ax) / den; // auf Diagonale 1–3
    if (s <= 0.0 || s >= 1.0 || t <= 0.0 || t >= 1.0) return { 1, 1, 1, 1 }; // nicht konvex
    const double ix = x0 + s * ax, iy = y0 + s * ay;
    double d[4];
    for (int i = 0; i < 4; ++i) d[i] = std::hypot (c[(size_t) (2 * i)] - ix, c[(size_t) (2 * i + 1)] - iy);
    std::array<double, 4> q {};
    for (int i = 0; i < 4; ++i) q[(size_t) i] = (d[i] + d[(i + 2) % 4]) / d[(i + 2) % 4];
    const double m = std::min ({ q[0], q[1], q[2], q[3] }); // nur Verhältnisse zählen: kleinstes Gewicht = 1
    for (auto& v : q) v /= m;
    return q;
}

double edgeBlend (double t, double gamma)
{
    t = std::clamp (t, 0.0, 1.0);
    const double f = t < 0.5 ? 0.5 * std::pow (2.0 * t, 2.0) : 1.0 - 0.5 * std::pow (2.0 * (1.0 - t), 2.0);
    return std::pow (f, 1.0 / std::max (0.1, gamma));
}
} // namespace avc
