#pragma once

#include <stdint.h>

int brightnessPercentage(uint8_t command);

class BrightnessControl {
 public:
  void updateSchedule(bool night);
  void touch(int x, int y);
  void release();
  uint8_t desired() const { return desired_; }

 private:
  uint8_t desired_ = 0;
  bool scheduleKnown_ = false;
  bool scheduledNight_ = false;
  bool manual_ = false;
  bool touching_ = false;
  bool swiping_ = false;
  int startX_ = 0;
  int startY_ = 0;
};
