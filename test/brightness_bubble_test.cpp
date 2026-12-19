#include "brightness_bubble.h"

#include <assert.h>
#include <string.h>

int main() {
  lv_init();
  lv_display_create(800, 480);
  lv_obj_t *screen = lv_screen_active();
  BrightnessBubble bubble;
  bubble.create(screen);
  lv_obj_t *container = lv_obj_get_child(screen, -1);
  lv_obj_t *label = lv_obj_get_child(container, 0);
  assert(lv_obj_has_flag(container, LV_OBJ_FLAG_HIDDEN));

  bubble.update(true, 400, 240, 0, 0);
  lv_obj_update_layout(screen);
  assert(!lv_obj_has_flag(container, LV_OBJ_FLAG_HIDDEN));
  assert(strcmp(lv_label_get_text(label), "100%") == 0);
  assert(lv_obj_get_width(label) <= lv_obj_get_content_width(container));
  assert(lv_obj_get_x(container) == 354);
  assert(lv_obj_get_y(container) == 170);

  bubble.update(true, 800, 0, 220, 10);
  assert(strcmp(lv_label_get_text(label), "100%") == 0);
  bubble.update(true, 800, 0, 220, 50);
  lv_obj_update_layout(screen);
  assert(strcmp(lv_label_get_text(label), "11%") == 0);
  assert(lv_obj_get_x(container) == 708);
  assert(lv_obj_get_y(container) == 20);

  bubble.update(true, 0, 480, 245, 100);
  lv_obj_update_layout(screen);
  assert(strcmp(lv_label_get_text(label), "0%") == 0);
  assert(lv_obj_get_x(container) == 0);
  assert(lv_obj_get_y(container) == 410);
  bubble.update(false, 0, 480, 245, 101);
  assert(lv_obj_has_flag(container, LV_OBJ_FLAG_HIDDEN));

  bubble.update(true, 400, 240, -1, 102);
  assert(!lv_obj_has_flag(container, LV_OBJ_FLAG_HIDDEN));
  assert(strcmp(lv_label_get_text(label), "--%") == 0);
  bubble.update(true, 400, 240, 244, 152);
  assert(strcmp(lv_label_get_text(label), "1%") == 0);
  lv_deinit();
}
