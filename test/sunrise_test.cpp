#include "sunrise.h"

#include <assert.h>
#include <stdlib.h>

int main() {
  struct SunriseCase {
    int year;
    int dayOfYear;
    int expectedUtcMinutes;
  };
  // Astral reference times, allowing for the NOAA approximation.
  const SunriseCase cases[] = {
      {2026, 0, 13 * 60 + 30},    {2026, 65, 12 * 60 + 54},
      {2026, 66, 12 * 60 + 52},   {2026, 171, 11 * 60 + 35},
      {2026, 304, 12 * 60 + 48},  {2026, 352, 13 * 60 + 24},
      {2028, 59, 13 * 60 + 1},
  };
  for (const SunriseCase &test : cases) {
    int minutes = -1;
    assert(calculateSunriseUtcMinutes(test.year, test.dayOfYear,
                                      29.54114291583522, -98.61875848844647,
                                      &minutes));
    assert(abs(minutes - test.expectedUtcMinutes) <= 3);
  }

  int minutes = 0;
  assert(!calculateSunriseUtcMinutes(2026, 365, 29.5, -98.6, &minutes));
  assert(!calculateSunriseUtcMinutes(2026, 0, 90.0, -98.6, &minutes));
  assert(!calculateSunriseUtcMinutes(2026, 171, 89.0, 0.0, &minutes));
  assert(!calculateSunriseUtcMinutes(2026, 0, 29.5, -98.6, nullptr));

  const time_t sunrise = 100000;
  assert(shouldDimAtNight(23, 30, sunrise + 600, sunrise));
  assert(!shouldDimAtNight(23, 29, sunrise + 600, sunrise));
  assert(shouldDimAtNight(0, 0, sunrise - 100, sunrise));
  assert(shouldDimAtNight(7, 0, sunrise - 1, sunrise));
  assert(!shouldDimAtNight(7, 0, sunrise, sunrise));
  return 0;
}
