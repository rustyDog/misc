#pragma once

#include <LovyanGFX.hpp>
#include <lgfx/v1/platforms/esp32s3/Bus_RGB.hpp>
#include <lgfx/v1/platforms/esp32s3/Panel_RGB.hpp>

class ClockDisplay : public lgfx::LGFX_Device {
  lgfx::Bus_RGB bus_;
  lgfx::Panel_RGB panel_;

public:
  ClockDisplay() {
    auto panelConfig = panel_.config();
    panelConfig.memory_width = 800;
    panelConfig.memory_height = 480;
    panelConfig.panel_width = 800;
    panelConfig.panel_height = 480;
    panelConfig.offset_x = 0;
    panelConfig.offset_y = 0;
    panel_.config(panelConfig);

    auto panelDetails = panel_.config_detail();
    panelDetails.use_psram = 1;
    panel_.config_detail(panelDetails);

    auto busConfig = bus_.config();
    busConfig.panel = &panel_;
    busConfig.pin_d0 = 21;
    busConfig.pin_d1 = 47;
    busConfig.pin_d2 = 48;
    busConfig.pin_d3 = 45;
    busConfig.pin_d4 = 38;
    busConfig.pin_d5 = 9;
    busConfig.pin_d6 = 10;
    busConfig.pin_d7 = 11;
    busConfig.pin_d8 = 12;
    busConfig.pin_d9 = 13;
    busConfig.pin_d10 = 14;
    busConfig.pin_d11 = 7;
    busConfig.pin_d12 = 17;
    busConfig.pin_d13 = 18;
    busConfig.pin_d14 = 3;
    busConfig.pin_d15 = 46;
    busConfig.pin_henable = 42;
    busConfig.pin_vsync = 41;
    busConfig.pin_hsync = 40;
    busConfig.pin_pclk = 39;
    busConfig.freq_write = 18000000;
    busConfig.hsync_polarity = 1;
    busConfig.hsync_pulse_width = 4;
    busConfig.hsync_back_porch = 8;
    busConfig.hsync_front_porch = 8;
    busConfig.vsync_polarity = 1;
    busConfig.vsync_pulse_width = 4;
    busConfig.vsync_back_porch = 8;
    busConfig.vsync_front_porch = 8;
    busConfig.pclk_idle_high = 1;
    bus_.config(busConfig);

    panel_.setBus(&bus_);
    setPanel(&panel_);
  }
};
