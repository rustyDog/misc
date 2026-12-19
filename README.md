# Daymark ESP32 Clock

Daymark is a Wi-Fi clock for the Elecrow CrowPanel Advance 7.0 (ESP32-S3,
800 x 480, board revision 1.5). The screen preview is in `index.html`; it uses
the computer browser's local time and does not connect to the ESP32.

## Firmware

Open this folder in VS Code with the PlatformIO IDE extension installed. Connect
the display over USB, select its serial port (previously detected as COM12), and
run PlatformIO's **Upload** task for the `advance-hmi` environment.

On first boot, the clock creates a Wi-Fi setup network named `Daymark-Clock`.
Connect a phone or computer to that network and open `http://192.168.4.1` to
choose the home Wi-Fi network. The clock then syncs from NTP and displays local
time, weekday, date, and the current outdoor temperature. No Wi-Fi credentials
are stored in the source files.

`include/clock_config.h` contains the supplied weather coordinates
(`29.54114291583522, -98.61875848844647`). Change them if the clock is moved.
The clock fetches the current temperature in Fahrenheit from Open-Meteo over
HTTPS every 15 minutes; the network request runs separately from LVGL rendering.
The browser preview uses the same location and refresh interval. Weather data
is provided by [Open-Meteo](https://open-meteo.com/).

The large clock uses a static, 190 px Montserrat glyph subset rendered directly
from the bundled font at its final size, so it avoids blurring from bitmap
upscaling and does not rely on LVGL object scaling. The RGB display uses
full-frame double buffering and flushes framebuffer cache changes before
presenting them.
The outside temperature uses a directly rasterized 70 px font when it fits;
longer readings use smaller fonts to remain within the panel.

For the display-glitch test, the clock hides seconds and redraws on minute
changes. Weather changes are shown on the next scheduled update; connection,
time-sync status, and touch brightness feedback can trigger additional updates.
The serial monitor reports each submitted RGB frame with its uptime.
RGB scanout and weather fetching continue between redraws. The pixel clock is
temporarily set to 16 MHz (previously 18 MHz) to test scanout stability.

If the display remains on dashes, check the status in the upper-right corner and
open PlatformIO's serial monitor at 115200 baud. `OFFLINE` means the board is
not connected to Wi-Fi; `RETRYING NTP` means it is connected but has not received
time. After an initial sync, the clock continues using its internal time during
Wi-Fi outages, though it may drift. Reconnection attempts do not block display
updates, and NTP sync restarts when Wi-Fi reconnects. A power loss requires
another network time sync. The monitor prints the connected IP address and each
NTP retry.

The default time zone is US Central, including daylight-saving changes. Change
`CLOCK_TIMEZONE` in `include/clock_config.h` if the clock will be used in a
different time zone.

The backlight dims to level 220 at 11:30 p.m. local time and returns to full
brightness at the calculated local sunrise. Sunrise is calculated from the
weather coordinates without internet access after time has been set. The result
is approximate and can differ slightly from observed sunrise. If time is not
yet available after startup, the backlight remains at its startup level until
the clock synchronizes. If sunrise cannot be calculated for the configured
location, the current brightness is retained and a message is logged.

After startup and Wi-Fi setup, swipe vertically on the screen to adjust the
backlight: toward the top for full brightness, toward the bottom to turn it
off. A bubble near your finger shows the current brightness while touching and
disappears on release. At 0% the backlight is off, so the bubble is not visible;
swipe upward again to restore it. A manual adjustment lasts
until the next scheduled change at sunrise or 11:30 p.m.; it also works while
Wi-Fi is offline. Touch operation at zero brightness needs verification on
the physical display.

## Printable stands

`clock_stand.scad` is a freestanding cradle; print two copies for the display.
The assembly thickness is approximately 12 mm; verify it at both contact points,
including any protrusions. Adjust `assembly_thickness` in OpenSCAD and export
an STL if needed. The default total slot clearance is 1 mm. Print the stand in
its exported orientation, flat on its side.

Each stand has a 2.5 mm blind pilot hole for an M3 thread, positioned for a
mounting-hole center 3 mm above the assembly's bottom edge. These measurements
are approximate: check the alignment before drilling or fastening anything.
Tap the pilot hole M3 before installing the display. Insert an M3 screw from the
front through the board's lower corner hole and into the stand; do not overtighten
or use a screw that bottoms out. A notch in the front lip allows screw access.

Position the stands on solid edges, clear of components and connectors, and
avoid pressure on the LCD. Check the fit and stability before leaving the clock
unattended; the design and screw alignment have not been tested with the
physical display.

The display pinout and controller startup are based on Elecrow's V1.3/V1.4/V1.5
hardware documentation and PlatformIO lesson:

- https://www.elecrow.com/pub/wiki/ESP32_Display-7.0_inch%28Advance_Series%29wiki.html
- https://www.elecrow.com/wiki/4.3_5.0_7.0_PlatformIO-01-LVGL_Light_Control.html
