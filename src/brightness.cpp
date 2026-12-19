#include "brightness.h"

#include <stdlib.h>

namespace {
constexpr int kSwipeThreshold = 20;
constexpr int kTopEdge = 16;
constexpr int kBottomEdge = 463;
constexpr int kMinimumBrightnessCommand = 244;
constexpr int kBacklightOffCommand = 245;

uint8_t commandForY(int y) {
  if (y <= kTopEdge) {
    return 0;
  }
  if (y >= kBottomEdge) {
    return kBacklightOffCommand;
  }
  constexpr int range = kBottomEdge - kTopEdge;
  return static_cast<uint8_t>(((y - kTopEdge) * kMinimumBrightnessCommand +
                               range / 2) / range);
}
}  // namespace

int brightnessPercentage(uint8_t command) {
  if (command >= kBacklightOffCommand) {
    return 0;
  }
  return 1 + ((kMinimumBrightnessCommand - command) * 99 +
              kMinimumBrightnessCommand / 2) / kMinimumBrightnessCommand;
}

void BrightnessControl::updateSchedule(bool night) {
  if (!scheduleKnown_ || night != scheduledNight_) {
    if (scheduleKnown_) {
      manual_ = false;
    }
    scheduleKnown_ = true;
    scheduledNight_ = night;
    if (!manual_) {
      desired_ = night ? 220 : 0;
    }
  }
}

void BrightnessControl::touch(int x, int y) {
  if (!touching_) {
    touching_ = true;
    startX_ = x;
    startY_ = y;
    return;
  }
  if (!swiping_) {
    const int dx = abs(x - startX_);
    const int dy = abs(y - startY_);
    if (dy < kSwipeThreshold || dy <= dx) {
      return;
    }
    swiping_ = true;
  }
  desired_ = commandForY(y);
  manual_ = true;
}

void BrightnessControl::release() {
  touching_ = false;
  swiping_ = false;
}
