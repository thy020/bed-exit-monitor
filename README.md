# Fall-Risk Monitor - ESP32

ESP32 bed-exit / fall-risk monitor for ENG40011 Innovation. Four load cells under the bed corners give total weight and centre of pressure (CoP). A state machine watches how far the CoP drifts from the person's settled position, then raises a warning or an alarm. Live data appears on a web dashboard served by the ESP32 itself.

## States

| State | Meaning | LEDs |
|---|---|---|
| EMPTY | No load on the bed | Green |
| SETTLING | Someone got in, waiting for a stable baseline | Loading animation |
| SAFE | Settled, CoP near baseline | Green |
| WATCH | CoP moving toward an edge | Yellow |
| WARNING | CoP close to an edge | Red |
| ALARM | Bed exited from WARNING. Stays on until acknowledged | Red |
| FAULT | A load cell stopped responding | Red |

## Hardware

- ESP32 dev board
- 4 × load cell + HX711 amplifier
- 3 LEDs (red / yellow / green) with resistors

| Cell | DT | SCK |
|---|---|---|
| FL (front-left) | 18 | 5 |
| FR (front-right) | 4 | 15 |
| BL (back-left) | 23 | 22 |
| BR (back-right) | 21 | 19 |

LEDs: red = GPIO 25, yellow = GPIO 26, green = GPIO 27.

Plate geometry (in `BedMonitor.ino`): cell span 170 × 270 mm, plate 203 × 294 mm.

## Software

- Arduino IDE with the **ESP32** board package (Espressif)
- No extra libraries to install. `HX711.cpp/.h` are included in this folder ([bogde/HX711](https://github.com/bogde/HX711), MIT licence). `WiFi`, `WebServer`, `ESPmDNS` and `Preferences` ship with the ESP32 core.

Keep the folder name and the `.ino` filename the same, otherwise the Arduino IDE won't open the sketch.

## Getting started

1. Open `LC_v3_d_w0111.ino`, select your ESP32 board and port, then upload.
2. Open the Serial Monitor at **115200** baud.
3. With the bed empty, send `t` to tare.
4. Calibrate with a known weight, e.g. `c 600` (full, 5 positions) or `q 600` (quick, centre only). Calibration is saved to flash.
5. Join the Wi-Fi network **`BedMonitor`** (password set in `AP_PASSWORD`, default `12345678`). Then open **http://192.168.4.1/** or **http://bedmonitor.local/**.

## Serial commands

| Cmd | Action |
|---|---|
| `t` | Tare (zero) |
| `c <g>` | Full calibration with a known weight |
| `q <g>` | Quick calibration (one common gain) |
| `g ...` | Set gains manually |
| `z` | Clear calibration |
| `a` | Acknowledge alarm / reset detector |
| `i` | Wi-Fi info |
| `r` | Toggle raw readings |
| `v` | Toggle verbose per-cell output |
| `p` | Pause/resume periodic output |
| `l` | Toggle CSV logging |
| `s` | Print settings |
| `h` / `?` | Help |

## Web endpoints

- `GET /` dashboard
- `GET /data` live readings (JSON)
- `GET /config` thresholds/config
- `POST /ack` acknowledge alarm
- `POST /tare` tare

## Tuning

Detector thresholds are constants near the top of `BedMonitor.ino`, under `DETECTOR THRESHOLDS`. They cover occupancy, stability, the WATCH entry/exit percentages, the WARNING displacement and the debounce times.
