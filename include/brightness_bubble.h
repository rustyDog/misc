#pragma once

#include <lvgl.h>
#include <stdint.h>

class BrightnessBubble {
 public:
  void create(lv_obj_t *screen);
  void update(bool touching, int x, int y, int appliedCommand, uint32_t now);

 private:
  lv_obj_t *bubble_ = nullptr;
  lv_obj_t *label_ = nullptr;
  bool visible_ = false;
  int percentage_ = -2;
  uint32_t lastUpdate_ = 0;
};
