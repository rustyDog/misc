#pragma once

#include <time.h>

// Sunrise offset from UTC midnight, in minutes; may fall outside 0..1439.
bool calculateSunriseUtcMinutes(int year, int dayOfYear, double latitude,
                                double longitude, int *minutes);

bool shouldDimAtNight(int localHour, int localMinute, time_t now,
                      time_t sunrise);
