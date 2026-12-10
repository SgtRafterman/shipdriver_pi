// Builds a ship-shaped polygon in lat/lon from antenna position,
// heading and AIS A/B/C/D dimensions. Pure C++ for testability.
#pragma once

#define _USE_MATH_DEFINES
#include <cmath>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include <vector>

#include "ais_static.h"

struct LatLon {
  double lat;
  double lon;
};

// Returns 5 points: stern-port, stern-starboard, starboard shoulder,
// bow tip, port shoulder. Heading in degrees true.
inline std::vector<LatLon> BuildShipOutline(double lat, double lon,
                                            double headingDeg,
                                            const ShipDims& d) {
  const double L = d.length();
  // Bow taper: 20% of length, but never more than 1.5 x beam.
  double taper = std::fmin(0.20 * L, 1.5 * d.beam());

  // Ship frame relative to antenna: x forward, y starboard (metres).
  const double xs[5] = {-(double)d.b, -(double)d.b, d.a - taper, (double)d.a,
                        d.a - taper};
  const double ys[5] = {-(double)d.c, (double)d.d, (double)d.d,
                        (d.d - d.c) / 2.0, -(double)d.c};

  const double h = headingDeg * M_PI / 180.0;
  const double sh = std::sin(h), ch = std::cos(h);
  const double mPerDegLat = 111320.0;
  const double mPerDegLon = 111320.0 * std::cos(lat * M_PI / 180.0);

  std::vector<LatLon> out;
  out.reserve(5);
  for (int i = 0; i < 5; ++i) {
    double east = xs[i] * sh + ys[i] * ch;
    double north = xs[i] * ch - ys[i] * sh;
    out.push_back({lat + north / mPerDegLat, lon + east / mPerDegLon});
  }
  return out;
}
