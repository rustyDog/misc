#include "brightness.h"
#include "sunrise.h"

#include <assert.h>

int main() {
  assert(brightnessPercentage(0) == 100);
  assert(brightnessPercentage(220) == 11);
  assert(brightnessPercentage(244) == 1);
  assert(brightnessPercentage(245) == 0);
  for (int command = 1; command <= 245; ++command) {
    assert(brightnessPercentage(command) <= brightnessPercentage(command - 1));
  }

  BrightnessControl brightness;
  brightness.updateSchedule(false);
  assert(brightness.desired() == 0);

  // Taps, jitter, and horizontal movement do not change brightness.
  brightness.touch(300, 240);
  brightness.touch(302, 250);
  brightness.release();
  assert(brightness.desired() == 0);
  brightness.touch(300, 240);
  brightness.touch(450, 280);
  brightness.release();
  assert(brightness.desired() == 0);

  // A swipe follows the absolute vertical position and reaches both endpoints.
  brightness.touch(300, 100);
  brightness.touch(300, 240);
  assert(brightness.desired() > 0 && brightness.desired() < 244);
  const uint8_t middle = brightness.desired();
  brightness.touch(300, 463);
  assert(brightness.desired() == 245);
  brightness.touch(300, 240);
  assert(brightness.desired() == middle);
  brightness.touch(300, 16);
  assert(brightness.desired() == 0);
  brightness.release();

  uint8_t previous = 0;
  for (int y = 0; y <= 480; ++y) {
    BrightnessControl position;
    position.touch(300, y < 240 ? 480 : 0);
    position.touch(300, y);
    assert(position.desired() >= previous);
    previous = position.desired();
  }
  assert(previous == 245);

  // Manual changes survive regular schedule updates, but not a transition.
  brightness.touch(300, 100);
  brightness.touch(300, 400);
  brightness.release();
  const uint8_t manualDay = brightness.desired();
  brightness.updateSchedule(false);
  assert(brightness.desired() == manualDay);
  brightness.updateSchedule(true);
  assert(brightness.desired() == 220);
  brightness.touch(300, 400);
  brightness.touch(300, 463);
  brightness.release();
  brightness.updateSchedule(true);
  assert(brightness.desired() == 245);
  brightness.updateSchedule(false);
  assert(brightness.desired() == 0);

  // A swipe before time is known survives the initial synchronization.
  BrightnessControl beforeSync;
  beforeSync.touch(100, 100);
  beforeSync.touch(100, 400);
  beforeSync.release();
  const uint8_t manualBeforeSync = beforeSync.desired();
  beforeSync.updateSchedule(true);
  assert(beforeSync.desired() == manualBeforeSync);
  beforeSync.updateSchedule(false);
  assert(beforeSync.desired() == 0);

  BrightnessControl scheduled;
  const time_t sunrise = 100000;
  scheduled.updateSchedule(shouldDimAtNight(23, 29, sunrise + 600, sunrise));
  scheduled.touch(300, 100);
  scheduled.touch(300, 400);
  scheduled.release();
  const uint8_t beforeNight = scheduled.desired();
  scheduled.updateSchedule(shouldDimAtNight(23, 29, sunrise + 600, sunrise));
  assert(scheduled.desired() == beforeNight);
  scheduled.updateSchedule(shouldDimAtNight(23, 30, sunrise + 600, sunrise));
  assert(scheduled.desired() == 220);
  scheduled.touch(300, 100);
  scheduled.touch(300, 463);
  scheduled.release();
  scheduled.updateSchedule(shouldDimAtNight(7, 0, sunrise - 1, sunrise));
  assert(scheduled.desired() == 245);
  scheduled.updateSchedule(shouldDimAtNight(7, 0, sunrise, sunrise));
  assert(scheduled.desired() == 0);
  return 0;
}
