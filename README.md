# FestiveOrb — Every Season. Every Celebration. Every Moment.

**Status: v0.1.0 PROTOTYPE — source prepared; first GitHub Actions build and hardware verification still required.**

Created and maintained by **John Christensen** — [@Tikishark777](https://github.com/Tikishark777).

FestiveOrb adds a year-round holiday clock to the dual-display ESP32 project family, alongside SkyOrb, TideLantern, and AstroOrb. The **left** 1.28-inch GC9A01 display shows an international clock decorated with the selected holiday's color palette. The **right** display shows a holiday illustration, countdown, greeting, fact, or upcoming calendar. It uses the original SkyOrb-compatible wiring and requires no sensors or new hardware.

**[Web installer and build guide](https://tikishark777.github.io/FestiveOrb/)** — available after this repo exists and its first successful GitHub Actions build has deployed Pages.

## What's included

- **Automatic or manual holiday mode.** Auto selects the next upcoming built-in event appropriate to the configured regional calendar, along with saved custom events. Manual mode permits any listed holiday, regardless of region.
- **Regional presets:** United States, United Kingdom, Ireland, Canada, Australia, and general Europe. These are **themed calendar presets**, not comprehensive legal/public-holiday schedules.
- **Three custom events** (birthdays, anniversaries, personal dates) with names and recurring month/day. February 29 events recur only in leap years.
- **Four right-display views:** illustrated countdown, greeting, short holiday fact, and next three holidays. Select one or rotate all four every 10/15/20/30/45/60 seconds.
- **International clock:** 12/24-hour, optional seconds, U.S./day-first/ISO date, date/time-zone offset based on user-selected location using Open-Meteo.
- **Simple phone dashboard:** set Wi-Fi, select city or coordinates, country preset, holiday mode, screen options and custom events; changes saved on ESP32.
- **Browser installer** using ESP Web Tools, with GitHub Actions building and deploying compiled firmware once the workflow passes.

### Built-in holidays

| Holiday | When | Notes |
| --- | --- | --- |
| Christmas Day | Dec 25 | All regions |
| Boxing Day | Dec 26 | Auto in UK/Canada/Australia; manual everywhere |
| St. Stephen's Day | Dec 26 | Auto in Ireland/general Europe; manual everywhere |
| New Year's Day | Jan 1 | All regions |
| Valentine's Day | Feb 14 | All regions |
| Easter Sunday | Computed | Western/Gregorian computus |
| Good Friday | Easter minus 2 days | Western calendar |
| Easter Monday | Easter plus 1 day | Western calendar |
| Whit Monday | Easter plus 50 days | The Monday after Pentecost |
| Halloween | Oct 31 | All regions |
| Thanksgiving | 4th Thu in Nov (US), 2nd Mon in Oct (Canada) | Auto only in corresponding regions |
| Independence Day | Jul 4 | US auto preset |
| St. Patrick's Day | Mar 17 | All regions |
| Mother's Day | 2nd Sun in May; UK/Ireland = Easter minus 21 days | Selected regional convention |
| Father's Day | 3rd Sun in June; Australia = 1st Sun in Sep | Selected regional convention |
| Veterans / Remembrance Day | Nov 11 | Regional display name |
| Canada Day | Jul 1 | Canada auto preset |
| Australia Day | Jan 26 | Australia auto preset |
| Bonfire Night | Nov 5 | UK auto preset |
| New Year's Eve | Dec 31 | All regions |
| Earth Day | Apr 22 | All regions |

**Calendar limits:** No observed/substitute public-holiday dates, school calendars or religious regional variations are implemented. Orthodox Easter is not computed. Some holidays are celebrated on different dates elsewhere. Event dates are used for personal countdowns, not advice on whether a business or government office is open. In automatic mode, the clock selects the **nearest upcoming event**, not necessarily the most popular holiday in the season; custom dates participate. A past manual selection counts down to the next year.

## Hardware (unchanged from SkyOrb)

| Seven-pin GC9A01 | Left clock | Right holiday display |
| --- | --- | --- |
| GND | GND | GND |
| VCC | **3.3 V** | **3.3 V** |
| SCL / CLK | GPIO 18 | GPIO 18 |
| SDA / MOSI | GPIO 23 | GPIO 23 |
| RES / RST | GPIO 21 | GPIO 4 |
| DC | GPIO 17 | GPIO 2 |
| CS | GPIO 16 | GPIO 5 |

Use an ESP-WROOM-32 30-pin board with two **1.28-inch, 240×240 GC9A01 7-pin SPI** TFT modules. Both share SPI clock and MOSI. Confirm the power specification of your own modules. A USB **data** cable is needed to flash the firmware.

## Install the first prototype

1. Create a **new public** repo named `FestiveOrb` under your GitHub account. Don't initialize it with another README.
2. Upload the **contents** of this ZIP, preserving `src/`, `scripts/`, `web-installer/`, `.github/workflows/`, and the root files.
3. Commit. Visit **Actions** and wait for **Build FestiveOrb firmware and web installer** to turn green. This build has not yet been completed locally. Resolve compile errors before flashing.
4. Set **Settings → Pages → Source: GitHub Actions** if required; open `https://tikishark777.github.io/FestiveOrb/` only after deployment succeeds.
5. Flash a **spare ESP32** from desktop Chrome/Edge. Flashing replaces previous firmware and may clear existing settings. Do not overwrite a working SkyOrb, TideLantern or AstroOrb unintentionally.
6. Connect your phone to **`FestiveOrb-Setup`**, password **`Festive2026!`**, then open **`http://192.168.4.1/`**.
7. Scan for and save your normal **2.4 GHz Wi-Fi**. Rejoin that home network with your phone. Read the device's IP, briefly shown on the left display during startup, and open **`http://<IP-address>/`**. The exact IP varies by router.
8. Choose a **location** via city search (requires Internet on the phone) or type coordinates; save it. The time-zone service can take a moment to update.
9. Under the phone dashboard, choose **region**, **Automatic or Manual**, desired **holiday**, **right-screen view** and **custom event(s)**; click **Apply all holiday & clock settings**.

The initial hotspot normally closes after roughly 15 minutes once the device is configured and connected. Restart the device to reopen its temporary setup window. Phones on isolated/guest networks may be unable to access the local dashboard.

## The four display views

1. **Holiday art + countdown:** illustrated celebration and days remaining. On the day itself shows "Today is the day!" and a holiday-specific greeting (such as "Merry Christmas!").
2. **Holiday art + greeting:** seasonal art, date and simple greeting.
3. **Holiday fun fact:** an offline short fact stored in the firmware (no online trivia calls).
4. **Upcoming holidays:** next three events from the selected regional calendar and configured custom slots.

Select **Rotate all four** for automatic rotation. The left clock stays independent. Screen animations in this prototype are lightweight decorative variations refreshed periodically; do not expect high-frame-rate video.

## Project structure

| File | Purpose |
| --- | --- |
| `src/main.cpp` | Holiday dates, ESP32 display drawing, clock, Wi-Fi, web APIs, preferences |
| `src/web_ui.h` | Phone settings and local web dashboard |
| `platformio.ini` | ESP32 board configuration and library dependencies |
| `scripts/prepare_installer.py` | Copies compiled bootloader and firmware files to web installer |
| `web-installer/index.html` | Public website and ESP Web Tools installer |
| `web-installer/manifest.json` | Installer metadata and ESP32 flashing offsets |
| `.github/workflows/build.yml` | Builds firmware and publishes GitHub Pages |

## Credits & safety

**Independent software project:** John Christensen, [@Tikishark777](https://github.com/Tikishark777). **Original dual-round-display hardware arrangement:** [GulfCoastMaker's SkyOrb](https://github.com/GulfCoastMaker/SkyOrb). **Printable enclosure inspiration:** [TopherPrints on MakerWorld](https://makerworld.com/en/@Topherprints_45), whose printable models are separately licensed. **Time-zone lookup and city search:** [Open-Meteo](https://open-meteo.com/). **USB installation:** [ESP Web Tools](https://esphome.github.io/esp-web-tools/). Libraries: Adafruit GFX, GC9A01A, ArduinoJson, ESP32 Arduino core, PlatformIO.

This prototype calls a read-only HTTPS time-zone API with **TLS certificate verification disabled**, so its downloaded information is not authenticated. The settings page is for trusted local networks, not public Internet exposure. Holiday facts are brief educational descriptions, not religious or historical reference works. No warranty of date accuracy or availability.

**License:** MIT for the firmware and original repository content. Third-party 3D designs, datasets and services have their own terms.
