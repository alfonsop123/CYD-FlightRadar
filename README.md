# CYD-FlightRadar

A standalone, dual-core live ADS-B flight radar for the **ESP32-2432S028R** ("Cheap Yellow Display" / **CYD**), supporting both **ILI9341** (original single-USB) and **ST7789** (newer 2USB) panels out of the box.

No API keys, no hardcoded Wi-Fi credentials, no hardcoded coordinates, and no personal info anywhere in the codebase — configure everything straight from your phone on first boot.

## Screenshots

> *Screenshots coming soon!*
>
> | Live Radar Sweep | Locked Aircraft Telemetry | First-Boot Setup Portal |
> | :---: | :---: | :---: |
> | `![Radar](docs/images/radar.png)` | `![Locked](docs/images/locked.png)` | `![Portal](docs/images/portal.png)` |

## Features

- **Zero-config first boot:** Captive AP portal (`CYD-FlightRadar-Setup` at `http://192.168.4.1`) powered by WiFiManager + persistent ESP32 NVS (`Preferences`).
- **Configurable from your phone:**
  - Wi-Fi SSID & password
  - Home latitude & longitude (defaults to `0.0, 0.0` until configured)
  - Radar radius (`5–250 nm`, default `25 nm`)
  - Poll interval (`5–600 s`, default `15 s`)
  - Data source:
    - **Default:** `adsb.fi` v2 public unfiltered endpoint (`https://opendata.adsb.fi/api/v2/lat/...`) — no API key, generous 1 req/s public limit
    - **Optional:** `adsb.lol` v2 public endpoint (`https://api.adsb.lol/v2/lat/...`) — note: anonymous keyless usage is limited to 500 req/day per IP
    - **Optional:** Custom local JSON feed URL (compatible with `dump1090` / `tar1090` / `readsb` `aircraft.json`)
  - Live **display color inversion** toggle (for ST7789 / 2USB vs ILI9341 panel batches)
  - Display rotation (landscape USB-right / USB-left)
  - Distance & speed units (`nm` / `kt` or `km` / `km/h`)
- **Dual-core FreeRTOS architecture:**
  - **Core 0:** Streams and filters ADS-B JSON with **ArduinoJson v7** (`DeserializationOption::Filter` over HTTP/1.0) so large payloads never stall the UI or exhaust ESP32 heap. Maintains the 64 closest aircraft sorted by distance with exact Haversine range and true bearing.
  - **Core 1:** Flicker-free **220 × 220 8-bit `TFT_eSprite`** circular radar (~48 KB contiguous SRAM, leaving ample headroom for TLS on non-PSRAM ESP32) featuring a smooth rotating phosphor sweep, concentric range rings, compass ticks, altitude-colored directional chevrons, speed leader vectors, emergency squawk alerts (`7500` / `7600` / `7700`), callsign labels, and a live telemetry sidebar.
- **Resistive touch controls (XPT2046):**
  - Tap any aircraft dot/chevron to lock onto it and inspect callsign, ICAO hex/type, distance, altitude (with climb/descent trend indicator), ground speed, and heading in the sidebar.
  - Tap the empty radar or sidebar card to clear the lock.
  - Tap the **Range button** (`25 NM` / `46 KM`) to cycle through `10 → 25 → 50 → 100 → 150 → 250 nm` and trigger an immediate re-fetch.
  - Tap the **Gear (`CFG`) button** (or hold the `BOOT` / `GPIO 0` button during power-up) to reopen the Wi-Fi setup portal anytime.

## Hardware Variants & Pinout

Both standard revisions of the **ESP32-2432S028R** share the same pin mapping and differ only in display controller and panel inversion defaults:

| Environment | Typical Board | Display Driver | Default Inversion | SPI Clock |
| :--- | :--- | :--- | :--- | :--- |
| `cyd_ili9341` | Original CYD (1× Micro-USB) | `ILI9341` | Off (`0`) | 55 MHz |
| `cyd_st7789` | Newer CYD 2USB (Micro-USB + USB-C) | `ST7789` (BGR) | On (`1`) | 40 MHz |

### Internal ESP32-2432S028R Wiring (no external wiring needed)

| Peripheral | Signal | ESP32 GPIO |
| :--- | :--- | :--- |
| **TFT Display (HSPI)** | MISO / MOSI / SCLK | `12` / `13` / `14` |
| | CS / DC / RST / BL | `15` / `2` / `-1` / `21` |
| **Touch XPT2046 (VSPI)** | CLK / MISO / MOSI | `25` / `39` / `32` |
| | CS / IRQ | `33` / `36` |
| **RGB LED (active LOW)** | R / G / B | `4` / `16` / `17` |
| **BOOT Button** | Active LOW | `0` |

## Flashing

### Option 1: Flash in Browser (ESP Web Tools — Recommended)

1. Open the GitHub Pages site (`https://alfonsop123.github.io/CYD-FlightRadar/`) in desktop **Chrome** or **Edge**.
2. Connect the CYD via a data-capable USB cable.
3. Click **Install** for either **ILI9341** or **ST7789** and select your serial port.

> To enable this automatically on your fork: open **Settings → Pages → Build and deployment → Source** and choose **GitHub Actions**.

### Option 2: Build & Flash with PlatformIO

```bash
# Clone the repo
git clone https://github.com/alfonsop123/CYD-FlightRadar.git
cd CYD-FlightRadar

# Build & flash ILI9341 (original single-USB CYD)
pio run -e cyd_ili9341 -t upload

# OR build & flash ST7789 (2USB CYD)
pio run -e cyd_st7789 -t upload

# Optional: open serial monitor (115200 baud)
pio device monitor
```

Each build also runs `scripts/merge_bin.py` to generate a single-file merged flash image at `.pio/build/<env>/<env>_merged.bin` (flashable at offset `0x0`).

### Option 3: Flash Prebuilt Binaries with `esptool`

Download the merged `.bin` from the **Releases** tab or GitHub Actions artifacts:

```bash
esptool.py --chip esp32 --baud 921600 write_flash 0x0 cyd-flightradar-ili9341-merged.bin
```

## First-Boot Configuration

1. On first boot (or if saved Wi-Fi cannot be reached), the onboard RGB LED turns **blue** and the screen displays setup instructions.
2. Connect your phone or laptop to the Wi-Fi access point **`CYD-FlightRadar-Setup`**.
3. The captive portal normally opens automatically. If not, navigate to **`http://192.168.4.1`**.
4. Enter your Wi-Fi network, home **Latitude / Longitude** (decimal degrees), radar radius, data source, and display options, then tap **Save**.
5. For local receivers (`dump1090` / `tar1090` / `readsb`), choose *Custom JSON URL* and enter your server's `aircraft.json` URL (for example `http://tar1090.local:8080/data/aircraft.json` or `http://192.0.2.10/aircraft.json`).

## Altitude Color Legend

| Color | Altitude Range |
| :--- | :--- |
| Gray | On ground / taxi |
| Orange | Below 5,000 ft |
| Yellow | 5,000 – 14,999 ft |
| Green | 15,000 – 27,999 ft |
| Cyan | 28,000 – 37,999 ft |
| Magenta | 38,000 ft and above |
| Flashing Red | Emergency squawk (`7500`, `7600`, `7700`) or emergency flag |

## Troubleshooting

- **Colors look negative or background is white:** Tap `CFG` (or hold `BOOT` at power-up) and toggle **Invert display colors**.
- **White screen after flashing:** Try the other display environment (`cyd_st7789` vs `cyd_ili9341`).
- **`SET HOME COORDS` overlay:** Coordinates default to `0.0, 0.0`. Open `CFG` and enter your actual latitude and longitude.
- **`HTTP 429` / Rate limited:** Switch back to `adsb.fi` v2 (recommended default) or increase the poll interval if using `adsb.lol` (anonymous keyless limit: 500 requests/day per IP).
- **Touch coordinates off or mirrored:** Ensure Display Rotation matches how your CYD is mounted (USB right vs USB left). Minor per-panel touch bounds can be tuned in `include/config.h` (`TS_MINX`, `TS_MAXX`, `TS_MINY`, `TS_MAXY`).

## Support

Questions, bug reports, or contributions? Open an [issue on GitHub](https://github.com/alfonsop123/CYD-FlightRadar/issues) or email [github@multiple-uses.site](mailto:github@multiple-uses.site).

## License

Released under the [MIT License](LICENSE).
