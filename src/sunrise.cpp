#include "sunrise.h"

#include <math.h>

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kRadiansPerDegree = kPi / 180.0;

bool isLeapYear(int year) {
  return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}
}  // namespace

bool calculateSunriseUtcMinutes(int year, int dayOfYear, double latitude,
                                double longitude, int *minutes) {
  const int daysInYear = isLeapYear(year) ? 366 : 365;
  if (minutes == nullptr || dayOfYear < 0 || dayOfYear >= daysInYear ||
      !isfinite(latitude) || !isfinite(longitude) ||
      latitude <= -90.0 || latitude >= 90.0 ||
      longitude < -180.0 || longitude > 180.0) {
    return false;
  }

  // NOAA's fractional-year solar equations, refined at the estimated sunrise.
  double sunriseMinutes = 360.0 - 4.0 * longitude;
  for (int iteration = 0; iteration < 2; ++iteration) {
    const double gamma = 2.0 * kPi / daysInYear *
                         (dayOfYear + (sunriseMinutes / 60.0 - 12.0) / 24.0);
    const double equationOfTime =
        229.18 * (0.000075 + 0.001868 * cos(gamma) - 0.032077 * sin(gamma) -
                  0.014615 * cos(2 * gamma) - 0.040849 * sin(2 * gamma));
    const double declination =
        0.006918 - 0.399912 * cos(gamma) + 0.070257 * sin(gamma) -
        0.006758 * cos(2 * gamma) + 0.000907 * sin(2 * gamma) -
        0.002697 * cos(3 * gamma) + 0.00148 * sin(3 * gamma);
    const double latitudeRadians = latitude * kRadiansPerDegree;
    const double cosineHourAngle =
        (cos(90.833 * kRadiansPerDegree) -
         sin(latitudeRadians) * sin(declination)) /
        (cos(latitudeRadians) * cos(declination));
    if (!isfinite(cosineHourAngle) || cosineHourAngle < -1.0 ||
        cosineHourAngle > 1.0) {
      return false;
    }
    const double hourAngleDegrees = acos(cosineHourAngle) / kRadiansPerDegree;
    sunriseMinutes = 720.0 - 4.0 * (longitude + hourAngleDegrees) -
                     equationOfTime;
  }
  *minutes = static_cast<int>(lround(sunriseMinutes));
  return true;
}

bool shouldDimAtNight(int localHour, int localMinute, time_t now,
                      time_t sunrise) {
  return localHour * 60 + localMinute >= 23 * 60 + 30 || now < sunrise;
}
