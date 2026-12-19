#include <Arduino.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <Wire.h>
#include <cJSON.h>
#include <esp_cache.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>
#include <esp_sntp.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <lvgl.h>
#include <math.h>
#include <time.h>

#include "brightness.h"
#include "brightness_bubble.h"
#include "clock_config.h"
#include "sunrise.h"

extern const lv_font_t lv_font_clock_190;
extern const lv_font_t lv_font_temperature_70;

namespace {
constexpr int kScreenWidth = 800;
constexpr int kScreenHeight = 480;
constexpr int kClockLabelX = 43;
constexpr int kClockLabelY = 124;
constexpr int kTemperatureLabelWidth = 190;
constexpr int kI2cSda = 15;
constexpr int kI2cScl = 16;
constexpr uint8_t kBacklightAddress = 0x30;
constexpr uint8_t kTouchAddress = 0x5D;
constexpr uint16_t kTouchStatusRegister = 0x814E;
constexpr uint32_t kBackground = 0x101724;
constexpr uint32_t kForeground = 0xE7EEFA;
constexpr uint32_t kMuted = 0x9AA8BB;
constexpr uint32_t kAccent = 0xFF9B56;
constexpr uint32_t kRule = 0x29364A;
constexpr unsigned long kNtpRetryIntervalMs = 30000;
constexpr uint32_t kDisplayRefreshIntervalMs = 60000;
constexpr uint32_t kWeatherRefreshIntervalMs = 15 * 60 * 1000;
constexpr uint32_t kWeatherRetryIntervalMs = 2 * 60 * 1000;
constexpr uint32_t kWeatherOfflineRetryIntervalMs = 30000;
constexpr uint32_t kBacklightRetryIntervalMs = 30000;
constexpr uint32_t kTouchPollIntervalMs = 20;
constexpr uint32_t kTouchErrorRetryIntervalMs = 1000;
constexpr uint8_t kDayBacklight = 0;

esp_lcd_panel_handle_t rgbPanel = nullptr;
SemaphoreHandle_t vsyncSemaphore = nullptr;
WiFiManager wifiManager;
portMUX_TYPE weatherMux = portMUX_INITIALIZER_UNLOCKED;
lv_obj_t *syncStatusLabel = nullptr;
lv_obj_t *timeLabel = nullptr;
lv_obj_t *periodLabel = nullptr;
lv_obj_t *dateLabel = nullptr;
lv_obj_t *weekdayLabel = nullptr;
lv_obj_t *calendarDateLabel = nullptr;
lv_obj_t *outsideTemperatureLabel = nullptr;
lv_obj_t *weatherStatusLabel = nullptr;
bool ntpStarted = false;
bool wifiWasConnected = false;
bool timeHasSynced = false;
time_t lastRenderedMinute = -1;
uint32_t lastDisplayUpdate = 0;
const char *syncStatusText = "CONNECTING";
unsigned long lastWifiAttempt = 0;
unsigned long lastNtpAttempt = 0;
uint32_t lastWeatherRenderRevision = UINT32_MAX;
BrightnessControl brightness;
BrightnessBubble brightnessBubble;
int appliedBacklight = -1;
uint32_t lastBacklightFailure = 0;
bool backlightRetryPending = false;
uint32_t lastTouchPoll = 0;
uint32_t lastTouchFailure = 0;
bool touchRetryPending = false;
bool ignoreTouchUntilRelease = false;
int touchTrackId = -1;
bool touchActive = false;
int touchX = 0;
int touchY = 0;
int sunriseYear = -1;
int sunriseDay = -1;
time_t todaySunrise = 0;
bool sunriseAvailable = false;

enum class WeatherStatus : uint8_t {
  LOCATION_REQUIRED,
  WIFI_OFFLINE,
  FETCHING,
  AVAILABLE,
  UNAVAILABLE,
};

struct WeatherSnapshot {
  WeatherStatus status;
  float temperatureFahrenheit;
  bool hasTemperature;
  uint32_t revision;
};

WeatherSnapshot weatherSnapshot = {
    WeatherStatus::LOCATION_REQUIRED, 0.0F, false, 0};

bool IRAM_ATTR onRgbVsync(esp_lcd_panel_handle_t,
                          const esp_lcd_rgb_panel_event_data_t *,
                          void *) {
  BaseType_t taskWoken = pdFALSE;
  xSemaphoreGiveFromISR(vsyncSemaphore, &taskWoken);
  return taskWoken == pdTRUE;
}

void displayFlush(lv_display_t *display, const lv_area_t *, uint8_t *pixels) {
  if (lv_display_flush_is_last(display)) {
    constexpr size_t frameBufferSize =
        kScreenWidth * kScreenHeight * sizeof(uint16_t);
    const esp_err_t syncError =
        esp_cache_msync(pixels, frameBufferSize,
                        ESP_CACHE_MSYNC_FLAG_DIR_C2M |
                            ESP_CACHE_MSYNC_FLAG_UNALIGNED);
    if (syncError != ESP_OK) {
      Serial.printf("RGB framebuffer cache sync failed: %s\n",
                    esp_err_to_name(syncError));
    } else {
      xSemaphoreTake(vsyncSemaphore, 0);
      const esp_err_t drawError = esp_lcd_panel_draw_bitmap(
          rgbPanel, 0, 0, kScreenWidth, kScreenHeight, pixels);
      if (drawError == ESP_OK) {
        xSemaphoreTake(vsyncSemaphore, pdMS_TO_TICKS(100));
        Serial.printf("RGB frame submitted at %lu ms.\n", millis());
      } else {
        Serial.printf("RGB frame presentation failed: %s\n",
                      esp_err_to_name(drawError));
      }
    }
  }
  lv_display_flush_ready(display);
}

uint32_t getLvglTick() {
  return millis();
}

bool i2cAddressFound(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

bool sendBoardCommand(uint8_t command) {
  Wire.beginTransmission(kBacklightAddress);
  Wire.write(command);
  const uint8_t error = Wire.endTransmission();
  if (error != 0) {
    Serial.printf("Board controller I2C command failed: %u\n", error);
    return false;
  }
  return true;
}

void resetBoardController() {
  Wire.beginTransmission(kBacklightAddress);
  Wire.write(static_cast<uint8_t>(250));
  Wire.endTransmission();
  pinMode(1, OUTPUT);
  digitalWrite(1, LOW);
  delay(120);
  pinMode(1, INPUT);
  delay(100);
}

void initializeBoardController() {
  delay(50);
  for (int attempt = 0; attempt < 30; ++attempt) {
    if (i2cAddressFound(kBacklightAddress) && i2cAddressFound(kTouchAddress)) {
      if (sendBoardCommand(kDayBacklight)) {
        appliedBacklight = kDayBacklight;
      }
      return;
    }
    resetBoardController();
  }
  Serial.println("Board controller or GT911 touch controller not detected on I2C.");
}

void initializeRgbDisplay() {
  vsyncSemaphore = xSemaphoreCreateBinary();
  if (vsyncSemaphore == nullptr) {
    Serial.println("Failed to create RGB VSYNC semaphore.");
    abort();
  }

  esp_lcd_rgb_panel_config_t panelConfig = {};
  panelConfig.clk_src = LCD_CLK_SRC_DEFAULT;
  panelConfig.timings.pclk_hz = 16000000;
  panelConfig.timings.h_res = kScreenWidth;
  panelConfig.timings.v_res = kScreenHeight;
  panelConfig.timings.hsync_pulse_width = 4;
  panelConfig.timings.hsync_back_porch = 8;
  panelConfig.timings.hsync_front_porch = 8;
  panelConfig.timings.vsync_pulse_width = 4;
  panelConfig.timings.vsync_back_porch = 8;
  panelConfig.timings.vsync_front_porch = 8;
  panelConfig.timings.flags.hsync_idle_low = 0;
  panelConfig.timings.flags.vsync_idle_low = 0;
  panelConfig.timings.flags.pclk_active_neg = 1;
  panelConfig.timings.flags.pclk_idle_high = 1;
  panelConfig.data_width = 16;
  panelConfig.bits_per_pixel = 16;
  panelConfig.num_fbs = 2;
  panelConfig.bounce_buffer_size_px = kScreenWidth * 20;
  panelConfig.dma_burst_size = 64;
  panelConfig.hsync_gpio_num = 40;
  panelConfig.vsync_gpio_num = 41;
  panelConfig.de_gpio_num = 42;
  panelConfig.pclk_gpio_num = 39;
  panelConfig.disp_gpio_num = -1;

  const int rgbPins[16] = {21, 47, 48, 45, 38, 9, 10, 11,
                           12, 13, 14, 7, 17, 18, 3, 46};
  for (int pin = 0; pin < 16; ++pin) {
    panelConfig.data_gpio_nums[pin] = rgbPins[pin];
  }
  panelConfig.flags.fb_in_psram = 1;
  panelConfig.flags.bb_invalidate_cache = 1;

  ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&panelConfig, &rgbPanel));
  Serial.println("RGB display: panel created.");
  esp_lcd_rgb_panel_event_callbacks_t callbacks = {};
  callbacks.on_vsync = onRgbVsync;
  ESP_ERROR_CHECK(
      esp_lcd_rgb_panel_register_event_callbacks(rgbPanel, &callbacks, nullptr));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(rgbPanel));
  ESP_ERROR_CHECK(esp_lcd_panel_init(rgbPanel));
  Serial.println("RGB display: panel initialized.");

  lv_init();
  lv_tick_set_cb(getLvglTick);
  lv_display_t *display = lv_display_create(kScreenWidth, kScreenHeight);
  lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
  lv_display_set_flush_cb(display, displayFlush);

  constexpr size_t frameBufferSize =
      kScreenWidth * kScreenHeight * sizeof(uint16_t);
  void *frameBuffer1 = nullptr;
  void *frameBuffer2 = nullptr;
  ESP_ERROR_CHECK(esp_lcd_rgb_panel_get_frame_buffer(
      rgbPanel, 2, &frameBuffer1, &frameBuffer2));
  if (frameBuffer1 == nullptr || frameBuffer2 == nullptr) {
    Serial.println("RGB frame buffer allocation failed.");
    abort();
  }
  lv_display_set_buffers(display, frameBuffer1, frameBuffer2, frameBufferSize,
                         LV_DISPLAY_RENDER_MODE_FULL);
  Serial.println("RGB display: LVGL framebuffers configured.");
}

lv_obj_t *createLabel(const char *text, int x, int y, int width,
                      const lv_font_t *font, uint32_t color) {
  lv_obj_t *label = lv_label_create(lv_screen_active());
  lv_label_set_text(label, text);
  lv_obj_set_pos(label, x, y);
  if (width > 0) {
    lv_obj_set_width(label, width);
  }
  lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
  lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN);
  return label;
}

void createRule(int x, int y, int width, int height) {
  lv_obj_t *rule = lv_obj_create(lv_screen_active());
  lv_obj_set_pos(rule, x, y);
  lv_obj_set_size(rule, width, height);
  lv_obj_set_style_bg_color(rule, lv_color_hex(kRule), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_border_width(rule, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(rule, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_all(rule, 0, LV_PART_MAIN);
}

void createClockUi() {
  lv_obj_t *screen = lv_screen_active();
  lv_obj_set_style_bg_color(screen, lv_color_hex(kBackground), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_border_width(screen, 0, LV_PART_MAIN);
  lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

  syncStatusLabel = createLabel("CONNECTING", 640, 45, 150,
                                &lv_font_montserrat_10, kMuted);

  createRule(558, 66, 1, 322);
  createRule(43, 409, 714, 1);
  createLabel("THE TIME, RIGHT NOW", 43, 105, 330,
              &lv_font_montserrat_10, kMuted);
  timeLabel = createLabel("--:--", kClockLabelX, kClockLabelY, 0,
                          &lv_font_clock_190, kForeground);
  periodLabel = createLabel("", 480, 102, 60,
                            &lv_font_montserrat_14, kMuted);
  dateLabel = createLabel("- Waiting for network time", 43, 318, 480,
                          &lv_font_montserrat_14, kAccent);

  createLabel("TODAY", 594, 124, 150, &lv_font_montserrat_10, kMuted);
  weekdayLabel = createLabel("-", 594, 151, 205,
                             &lv_font_montserrat_26, kForeground);
  calendarDateLabel = createLabel("-", 594, 189, 205,
                                  &lv_font_montserrat_16, kAccent);
  createRule(594, 232, 163, 1);
  createLabel("OUTSIDE NOW", 594, 250, 160,
              &lv_font_montserrat_10, kMuted);
  outsideTemperatureLabel = createLabel("--\xC2\xB0" "F", 594, 271,
                                        kTemperatureLabelWidth,
                                        &lv_font_temperature_70, kForeground);
  weatherStatusLabel = createLabel("LOCATION NEEDED", 594, 338, 160,
                                   &lv_font_montserrat_10, kMuted);

  createLabel("DISPLAY", 43, 421, 60, &lv_font_montserrat_10, kMuted);
  createLabel("800 x 480", 96, 420, 110, &lv_font_montserrat_12, kForeground);
  createLabel("ESP32 CLOCK", 352, 421, 150, &lv_font_montserrat_10, kMuted);
  createLabel("FORMAT", 665, 421, 65, &lv_font_montserrat_10, kMuted);
  createLabel("12-HOUR", 716, 420, 90, &lv_font_montserrat_12, kForeground);
  brightnessBubble.create(screen);
}

void beginTimeSync() {
  esp_sntp_set_sync_status(SNTP_SYNC_STATUS_RESET);
  configTzTime(CLOCK_TIMEZONE, "time.google.com", "pool.ntp.org",
               "time.cloudflare.com");
  ntpStarted = true;
  lastNtpAttempt = millis();
  Serial.printf("Started NTP sync with timezone %s.\n", CLOCK_TIMEZONE);
}

void updateClock(const struct tm &localTime) {
  int hour = localTime.tm_hour % 12;
  if (hour == 0) {
    hour = 12;
  }

  char timeText[8];
  char periodText[3];
  char formattedDate[48];
  char dateText[52];
  char weekday[16];
  char calendarDate[32];
  snprintf(timeText, sizeof(timeText), "%d:%02d", hour, localTime.tm_min);
  snprintf(periodText, sizeof(periodText), "%s", localTime.tm_hour < 12 ? "AM" : "PM");
  strftime(formattedDate, sizeof(formattedDate), "%A, %B %d, %Y", &localTime);
  snprintf(dateText, sizeof(dateText), "- %s", formattedDate);
  strftime(weekday, sizeof(weekday), "%A", &localTime);
  strftime(calendarDate, sizeof(calendarDate), "%B %d, %Y", &localTime);
  lv_label_set_text(timeLabel, timeText);
  lv_label_set_text(periodLabel, periodText);
  lv_label_set_text(dateLabel, dateText);
  lv_label_set_text(weekdayLabel, weekday);
  lv_label_set_text(calendarDateLabel, calendarDate);
  lv_obj_update_layout(timeLabel);
  Serial.printf("Clock display update: %s %s (label=%s, width=%ld)\n",
                timeText, periodText, lv_label_get_text(timeLabel),
                static_cast<long>(lv_obj_get_width(timeLabel)));
}

void setSyncStatus(const char *text) {
  syncStatusText = text;
}

bool weatherLocationConfigured() {
  return CLOCK_WEATHER_LATITUDE >= -90.0 &&
         CLOCK_WEATHER_LATITUDE <= 90.0 &&
         CLOCK_WEATHER_LONGITUDE >= -180.0 &&
         CLOCK_WEATHER_LONGITUDE <= 180.0;
}

bool findLocalSunrise(const struct tm &localTime, time_t *sunrise) {
  struct tm localNoon = localTime;
  localNoon.tm_hour = 12;
  localNoon.tm_min = 0;
  localNoon.tm_sec = 0;
  localNoon.tm_isdst = -1;
  const time_t noon = mktime(&localNoon);
  if (noon == static_cast<time_t>(-1)) {
    return false;
  }
  constexpr time_t secondsPerDay = 24 * 60 * 60;
  const time_t utcMidnight = noon - ((noon % secondsPerDay + secondsPerDay) %
                                     secondsPerDay);
  for (int dayOffset = -1; dayOffset <= 1; ++dayOffset) {
    const time_t utcDay = utcMidnight + dayOffset * secondsPerDay;
    struct tm utcDate;
    int minutes;
    if (gmtime_r(&utcDay, &utcDate) == nullptr ||
        !calculateSunriseUtcMinutes(utcDate.tm_year + 1900, utcDate.tm_yday,
                                    CLOCK_WEATHER_LATITUDE,
                                    CLOCK_WEATHER_LONGITUDE, &minutes)) {
      continue;
    }
    const time_t candidate = utcDay + static_cast<time_t>(minutes) * 60;
    struct tm candidateLocal;
    if (localtime_r(&candidate, &candidateLocal) != nullptr &&
        candidateLocal.tm_year == localTime.tm_year &&
        candidateLocal.tm_yday == localTime.tm_yday) {
      *sunrise = candidate;
      return true;
    }
  }
  return false;
}

void updateBacklightSchedule(time_t now, const struct tm &localTime) {
  if (sunriseYear != localTime.tm_year || sunriseDay != localTime.tm_yday) {
    sunriseYear = localTime.tm_year;
    sunriseDay = localTime.tm_yday;
    sunriseAvailable = findLocalSunrise(localTime, &todaySunrise);
    if (sunriseAvailable) {
      struct tm sunriseLocal;
      if (localtime_r(&todaySunrise, &sunriseLocal) != nullptr) {
        Serial.printf("Today's calculated sunrise: %02d:%02d.\n",
                      sunriseLocal.tm_hour, sunriseLocal.tm_min);
      }
    } else {
      Serial.println("Sunrise unavailable for configured location and date; "
                     "retaining backlight level.");
    }
  }
  if (!sunriseAvailable) {
    return;
  }
  brightness.updateSchedule(shouldDimAtNight(localTime.tm_hour, localTime.tm_min,
                                             now, todaySunrise));
}

void applyBacklight() {
  const uint8_t desired = brightness.desired();
  if (appliedBacklight == desired) {
    backlightRetryPending = false;
    return;
  }
  if (backlightRetryPending &&
      millis() - lastBacklightFailure < kBacklightRetryIntervalMs) {
    return;
  }
  if (sendBoardCommand(desired)) {
    appliedBacklight = desired;
    backlightRetryPending = false;
    Serial.printf("Backlight set to %u.\n", desired);
  } else {
    lastBacklightFailure = millis();
    backlightRetryPending = true;
  }
}

bool readTouchRegister(uint16_t reg, uint8_t *buffer, size_t length) {
  Wire.beginTransmission(kTouchAddress);
  Wire.write(static_cast<uint8_t>(reg >> 8));
  Wire.write(static_cast<uint8_t>(reg));
  const uint8_t error = Wire.endTransmission(false);
  if (error != 0) {
    Serial.printf("GT911 register read failed: I2C error %u.\n", error);
    return false;
  }
  const size_t received = Wire.requestFrom(kTouchAddress, length);
  if (received != length) {
    Serial.printf("GT911 register read incomplete: %u of %u bytes.\n",
                  static_cast<unsigned>(received), static_cast<unsigned>(length));
    while (Wire.available()) {
      Wire.read();
    }
    return false;
  }
  for (size_t i = 0; i < length; ++i) {
    buffer[i] = static_cast<uint8_t>(Wire.read());
  }
  return true;
}

bool clearTouchStatus() {
  Wire.beginTransmission(kTouchAddress);
  Wire.write(static_cast<uint8_t>(kTouchStatusRegister >> 8));
  Wire.write(static_cast<uint8_t>(kTouchStatusRegister));
  Wire.write(static_cast<uint8_t>(0));
  const uint8_t error = Wire.endTransmission();
  if (error != 0) {
    Serial.printf("GT911 status clear failed: I2C error %u.\n", error);
    return false;
  }
  return true;
}

void pollTouch() {
  const uint32_t now = millis();
  if (touchRetryPending && now - lastTouchFailure < kTouchErrorRetryIntervalMs) {
    return;
  }
  if (now - lastTouchPoll < kTouchPollIntervalMs) {
    return;
  }
  lastTouchPoll = now;
  uint8_t status;
  uint8_t point[5];
  if (!readTouchRegister(kTouchStatusRegister, &status, 1)) {
    touchRetryPending = true;
  } else if ((status & 0x80) == 0) {
    touchRetryPending = false;
    return;
  } else {
    const uint8_t count = status & 0x0F;
    if (count == 1 &&
        !readTouchRegister(kTouchStatusRegister + 1, point, sizeof(point))) {
      touchRetryPending = true;
    } else if (!clearTouchStatus()) {
      touchRetryPending = true;
    } else {
      touchRetryPending = false;
      if (count == 0) {
        brightness.release();
        touchActive = false;
        touchTrackId = -1;
        ignoreTouchUntilRelease = false;
      } else if (count != 1) {
        brightness.release();
        touchActive = false;
        touchTrackId = -1;
        ignoreTouchUntilRelease = true;
      } else if (!ignoreTouchUntilRelease) {
        const int id = point[0] & 0x0F;
        const int x = point[1] | (point[2] << 8);
        const int y = point[3] | (point[4] << 8);
        if (x > kScreenWidth || y > kScreenHeight ||
            (touchTrackId >= 0 && id != touchTrackId)) {
          Serial.println("GT911 touch coordinates or tracking ID invalid.");
          brightness.release();
          touchActive = false;
          touchTrackId = -1;
          ignoreTouchUntilRelease = true;
        } else {
          touchTrackId = id;
          brightness.touch(x, y);
          touchX = x;
          touchY = y;
          touchActive = true;
        }
      }
      return;
    }
  }
  lastTouchFailure = now;
  brightness.release();
  touchActive = false;
  touchTrackId = -1;
}

void setWeatherStatus(WeatherStatus status) {
  portENTER_CRITICAL(&weatherMux);
  weatherSnapshot.status = status;
  ++weatherSnapshot.revision;
  portEXIT_CRITICAL(&weatherMux);
}

void setWeatherTemperature(float temperatureFahrenheit) {
  portENTER_CRITICAL(&weatherMux);
  weatherSnapshot.status = WeatherStatus::AVAILABLE;
  weatherSnapshot.temperatureFahrenheit = temperatureFahrenheit;
  weatherSnapshot.hasTemperature = true;
  ++weatherSnapshot.revision;
  portEXIT_CRITICAL(&weatherMux);
}

WeatherSnapshot getWeatherSnapshot() {
  WeatherSnapshot snapshot;
  portENTER_CRITICAL(&weatherMux);
  snapshot = weatherSnapshot;
  portEXIT_CRITICAL(&weatherMux);
  return snapshot;
}

void renderWeatherPanel() {
  const WeatherSnapshot snapshot = getWeatherSnapshot();
  if (snapshot.revision == lastWeatherRenderRevision) {
    return;
  }
  lastWeatherRenderRevision = snapshot.revision;

  char temperatureText[16];
  if (snapshot.hasTemperature) {
    snprintf(temperatureText, sizeof(temperatureText), "%.0f\xC2\xB0" "F",
             snapshot.temperatureFahrenheit);
  } else {
    snprintf(temperatureText, sizeof(temperatureText), "--\xC2\xB0" "F");
  }
  const lv_font_t *temperatureFont = &lv_font_temperature_70;
  if (lv_text_get_width(temperatureText, strlen(temperatureText),
                        temperatureFont, 0) > kTemperatureLabelWidth) {
    temperatureFont = &lv_font_montserrat_48;
    if (lv_text_get_width(temperatureText, strlen(temperatureText),
                          temperatureFont, 0) > kTemperatureLabelWidth) {
      temperatureFont = &lv_font_montserrat_26;
    }
  }
  lv_obj_set_style_text_font(outsideTemperatureLabel, temperatureFont,
                             LV_PART_MAIN);
  lv_label_set_text(outsideTemperatureLabel, temperatureText);

  const char *statusText = "NO WEATHER DATA";
  switch (snapshot.status) {
    case WeatherStatus::LOCATION_REQUIRED:
      statusText = "LOCATION NEEDED";
      break;
    case WeatherStatus::WIFI_OFFLINE:
      statusText = "WIFI OFFLINE";
      break;
    case WeatherStatus::FETCHING:
      statusText = "FETCHING";
      break;
    case WeatherStatus::AVAILABLE:
      statusText = "OPEN-METEO";
      break;
    case WeatherStatus::UNAVAILABLE:
      statusText = "NO WEATHER DATA";
      break;
  }
  lv_label_set_text(weatherStatusLabel, statusText);
}

struct WeatherResponse {
  char body[512];
  size_t length;
  bool overflowed;
};

esp_err_t onWeatherHttpEvent(esp_http_client_event_t *event) {
  if (event->event_id != HTTP_EVENT_ON_DATA) {
    return ESP_OK;
  }

  WeatherResponse *response =
      static_cast<WeatherResponse *>(event->user_data);
  const size_t available = sizeof(response->body) - response->length - 1;
  if (static_cast<size_t>(event->data_len) > available) {
    response->overflowed = true;
    return ESP_OK;
  }
  memcpy(response->body + response->length, event->data,
         static_cast<size_t>(event->data_len));
  response->length += static_cast<size_t>(event->data_len);
  response->body[response->length] = '\0';
  return ESP_OK;
}

bool fetchOutsideTemperature(float *temperatureFahrenheit) {
  char url[256];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.4f"
           "&longitude=%.4f&current=temperature_2m"
           "&temperature_unit=fahrenheit&timezone=auto",
           static_cast<double>(CLOCK_WEATHER_LATITUDE),
           static_cast<double>(CLOCK_WEATHER_LONGITUDE));

  WeatherResponse response = {};
  esp_http_client_config_t config = {};
  config.url = url;
  config.event_handler = onWeatherHttpEvent;
  config.user_data = &response;
  config.crt_bundle_attach = esp_crt_bundle_attach;
  config.timeout_ms = 5000;
  config.buffer_size = 512;

  esp_http_client_handle_t client = esp_http_client_init(&config);
  if (client == nullptr) {
    Serial.println("Weather request could not initialize HTTP client.");
    return false;
  }

  const esp_err_t requestError = esp_http_client_perform(client);
  const int statusCode = esp_http_client_get_status_code(client);
  esp_http_client_cleanup(client);
  if (requestError != ESP_OK) {
    Serial.printf("Weather request failed: %s.\n",
                  esp_err_to_name(requestError));
    return false;
  }
  if (statusCode != 200 || response.overflowed) {
    Serial.printf("Weather response unavailable (HTTP %d, overflow=%s).\n",
                  statusCode, response.overflowed ? "yes" : "no");
    return false;
  }

  cJSON *root = cJSON_Parse(response.body);
  cJSON *current = root != nullptr
                       ? cJSON_GetObjectItemCaseSensitive(root, "current")
                       : nullptr;
  cJSON *temperature =
      current != nullptr
          ? cJSON_GetObjectItemCaseSensitive(current, "temperature_2m")
          : nullptr;
  const bool validTemperature =
      cJSON_IsNumber(temperature) && isfinite(temperature->valuedouble);
  if (validTemperature) {
    *temperatureFahrenheit = static_cast<float>(temperature->valuedouble);
  }
  cJSON_Delete(root);
  if (!validTemperature) {
    Serial.println("Weather response did not contain a valid current temperature.");
  }
  return validTemperature;
}

void weatherTask(void *) {
  while (true) {
    uint32_t retryInterval = kWeatherRefreshIntervalMs;
    if (!weatherLocationConfigured()) {
      setWeatherStatus(WeatherStatus::LOCATION_REQUIRED);
    } else if (WiFi.status() != WL_CONNECTED) {
      setWeatherStatus(WeatherStatus::WIFI_OFFLINE);
      retryInterval = kWeatherOfflineRetryIntervalMs;
    } else {
      setWeatherStatus(WeatherStatus::FETCHING);
      float temperatureFahrenheit = 0.0F;
      if (fetchOutsideTemperature(&temperatureFahrenheit)) {
        setWeatherTemperature(temperatureFahrenheit);
      } else {
        setWeatherStatus(WeatherStatus::UNAVAILABLE);
        retryInterval = kWeatherRetryIntervalMs;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(retryInterval));
  }
}

void connectToWifi() {
  if (wifiManager.autoConnect("Daymark-Clock")) {
    wifiWasConnected = true;
    ntpStarted = false;
    timeHasSynced = false;
    setSyncStatus("SYNCING TIME");
    const String ipAddress = WiFi.localIP().toString();
    Serial.printf("Wi-Fi connected: IP=%s, RSSI=%d dBm.\n",
                  ipAddress.c_str(), WiFi.RSSI());
    beginTimeSync();
  } else {
    Serial.printf("Wi-Fi connection unavailable (status %d); retrying.\n",
                  static_cast<int>(WiFi.status()));
    setSyncStatus("OFFLINE");
    lastWifiAttempt = millis();
  }
}
}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.println("Clock setup: starting I2C.");
  Wire.begin(kI2cSda, kI2cScl);
  initializeBoardController();
  Serial.println("Clock setup: initializing RGB display.");
  initializeRgbDisplay();
  Serial.println("Clock setup: creating clock UI.");
  createClockUi();
  Serial.println("Clock setup: rendering initial screen.");
  lv_timer_handler();
  lastDisplayUpdate = millis();
  Serial.println("Clock setup: initial screen rendered.");

  const BaseType_t weatherTaskCreated =
      xTaskCreatePinnedToCore(weatherTask, "weather", 8192, nullptr, 1,
                              nullptr, 0);
  if (weatherTaskCreated != pdPASS) {
    Serial.println("Weather task creation failed.");
    setWeatherStatus(WeatherStatus::UNAVAILABLE);
  }

  Serial.println("Clock setup: connecting to Wi-Fi.");
  wifiManager.setConnectTimeout(20);
  wifiManager.setConfigPortalTimeout(180);
  connectToWifi();
}

void loop() {
  const time_t now = time(nullptr);
  struct tm localTime;
  const bool timeValid = localtime_r(&now, &localTime) != nullptr &&
                         localTime.tm_year >= (2022 - 1900);
  bool refreshDisplay = false;
  if (WiFi.status() != WL_CONNECTED) {
    if (wifiWasConnected) {
      wifiWasConnected = false;
      ntpStarted = false;
      timeHasSynced = false;
      setSyncStatus("OFFLINE");
      refreshDisplay = true;
      Serial.println("Wi-Fi disconnected.");
    }
    if (millis() - lastWifiAttempt >= 30000) {
      lastWifiAttempt = millis();
      if (timeValid) {
        if (!WiFi.enableSTA(true) || !WiFi.reconnect()) {
          Serial.println("Wi-Fi reconnect request failed; retrying.");
        }
      } else {
        connectToWifi();
      }
    }
  } else {
    if (!wifiWasConnected) {
      wifiWasConnected = true;
      ntpStarted = false;
      timeHasSynced = false;
      lastRenderedMinute = -1;
      setSyncStatus("SYNCING TIME");
      beginTimeSync();
      refreshDisplay = true;
    }
    if (!ntpStarted) {
      beginTimeSync();
    }

    if (esp_sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
      timeHasSynced = true;
      setSyncStatus("TIME SYNCED");
      refreshDisplay = true;
      Serial.println("NTP time synchronized.");
    } else if (!timeHasSynced &&
               millis() - lastNtpAttempt >= kNtpRetryIntervalMs) {
      setSyncStatus("RETRYING NTP");
      refreshDisplay = true;
      Serial.println("NTP time not received; restarting sync with fallback servers.");
      beginTimeSync();
    }
  }

  if (timeValid) {
    updateBacklightSchedule(now, localTime);
    const time_t currentMinute = now / 60;
    if (currentMinute != lastRenderedMinute) {
      lastRenderedMinute = currentMinute;
      updateClock(localTime);
      refreshDisplay = true;
    }
  }

  pollTouch();
  applyBacklight();
  brightnessBubble.update(touchActive, touchX, touchY, appliedBacklight, millis());

  if (!timeValid && millis() - lastDisplayUpdate >= kDisplayRefreshIntervalMs) {
    refreshDisplay = true;
    if (WiFi.status() == WL_CONNECTED) {
      lv_label_set_text(timeLabel, "--:--");
      lv_label_set_text(dateLabel, "- Waiting for network time");
    }
  }
  if (refreshDisplay) {
    lastDisplayUpdate = millis();
    lv_label_set_text(syncStatusLabel, syncStatusText);
    renderWeatherPanel();
  }
  lv_timer_handler();
  delay(5);
}
