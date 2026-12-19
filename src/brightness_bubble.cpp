#include "brightness_bubble.h"

#include "brightness.h"

#include <stdio.h>

namespace {
constexpr int kBubbleWidth = 92;
constexpr int kBubbleHeight = 50;
constexpr int kFingerGap = 20;
constexpr uint32_t kUpdateIntervalMs = 50;

int clampPosition(int value, int maximum) {
  if (value < 0) {
    return 0;
  }
  return value > maximum ? maximum : value;
}
}  // namespace

void BrightnessBubble::create(lv_obj_t *screen) {
  bubble_ = lv_obj_create(screen);
  lv_obj_set_size(bubble_, kBubbleWidth, kBubbleHeight);
  lv_obj_set_style_bg_color(bubble_, lv_color_hex(0x29364A), 0);
  lv_obj_set_style_bg_opa(bubble_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(bubble_, lv_color_hex(0xFF9B56), 0);
  lv_obj_set_style_border_width(bubble_, 2, 0);
  lv_obj_set_style_radius(bubble_, kBubbleHeight / 2, 0);
  lv_obj_set_style_pad_all(bubble_, 0, 0);
  lv_obj_clear_flag(bubble_, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(bubble_, LV_OBJ_FLAG_HIDDEN);

  label_ = lv_label_create(bubble_);
  lv_obj_set_style_text_font(label_, &lv_font_montserrat_26, 0);
  lv_obj_set_style_text_color(label_, lv_color_hex(0xE7EEFA), 0);
  lv_obj_center(label_);
}

void BrightnessBubble::update(bool touching, int x, int y, int appliedCommand,
                              uint32_t now) {
  if (!touching) {
    if (visible_) {
      lv_obj_add_flag(bubble_, LV_OBJ_FLAG_HIDDEN);
      visible_ = false;
    }
    return;
  }
  if (visible_ && now - lastUpdate_ < kUpdateIntervalMs) {
    return;
  }
  lastUpdate_ = now;
  const int percentage = appliedCommand < 0
                             ? -1
                             : brightnessPercentage(
                                   static_cast<uint8_t>(appliedCommand));
  if (percentage != percentage_) {
    char text[5];
    if (percentage < 0) {
      snprintf(text, sizeof(text), "--%%");
    } else {
      snprintf(text, sizeof(text), "%d%%", percentage);
    }
    lv_label_set_text(label_, text);
    percentage_ = percentage;
  }
  lv_display_t *display = lv_obj_get_display(bubble_);
  const int left = clampPosition(
      x - kBubbleWidth / 2,
      lv_display_get_horizontal_resolution(display) - kBubbleWidth);
  int top = y - kBubbleHeight - kFingerGap;
  if (top < 0) {
    top = y + kFingerGap;
  }
  top = clampPosition(
      top, lv_display_get_vertical_resolution(display) - kBubbleHeight);
  lv_obj_set_pos(bubble_, left, top);
  if (!visible_) {
    lv_obj_clear_flag(bubble_, LV_OBJ_FLAG_HIDDEN);
    visible_ = true;
  }
}
