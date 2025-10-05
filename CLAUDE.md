# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

ESP32 WizMote LED Controller: wireless LED brightness control using WizMote remote via ESP-NOW protocol with web-based configuration portal.

**Target Hardware:** ESP32-C3 (or compatible ESP32), WizMote remote, LED on GPIO 8

## Build & Upload

**Arduino IDE:**
```bash
# 1. Open esp32-wizmote-led-dim.ino
# 2. Select board: "ESP32-C3 Dev Module" (or your ESP32 variant)
# 3. Select correct COM port
# 4. Click Upload
```

**Monitor Serial Output:**
```bash
# Tools → Serial Monitor (115200 baud)
```

## Architecture

### State Management

The codebase uses **three global struct instances** to organize state:

- **`led`** (LEDState): Current/target brightness, level tracking, fade state
- **`config`** (ConfigData): User configuration (button, SSID, brightness levels, fade speed)
- **`portal`** (PortalState): Web server, DNS server, NVS preferences, captive portal state

**Critical:** Always access state through these instances (e.g., `led.currentLevel`, `config.configuredButton`, `portal.apActive`), never as standalone variables.

### Core Subsystems

**ESP-NOW Reception** (`onEspNowRecv`):
- Parses WizMote packets using `wizmote_protocol.h`
- Validates button code at byte 6 (fixed position in protocol)
- Updates `led` state and calls `updateConnectionlessPowerSave()`
- Debounced via `portal.lastButtonPress` (500ms)

**PWM Fade Loop** (`loop`):
- Incremental fade: adjusts `led.currentBrightness` toward `led.targetBrightness` by `config.fadeStep` every 10ms
- Linear mapping (not gamma): percentToPWM() converts user % to 0-255 PWM
- Idle polling at 250ms when brightness stable

**Captive Portal**:
- WiFi AP + DNS redirect to 192.168.4.1
- Web handlers in main .ino: `/` (config UI), `/save` (persist to NVS), `/api/toggle`, `/api/next`
- HTML templates stored in PROGMEM: `html_template.h`, `confirmation_template.h`
- Auto-timeout after 10 minutes of inactivity
- XSS protection via `htmlEscape()` for user inputs

**Power Management**:
- WiFi TX reduced to 8dBm (from 20dBm default)
- Dynamic connectionless power save: enabled when LED off, disabled when on
- DFS + auto light sleep configured in `setup()`

### File Structure

```
esp32-wizmote-led-dim.ino   - Main firmware (~650 lines)
Config.h                     - All constants, defaults, timing, pins
wizmote_protocol.h           - WizMote packet parser (byte 6 = button code)
html_template.h              - Main configuration web UI (PROGMEM)
confirmation_template.h      - Save confirmation page (PROGMEM)
```

### Configuration Constants (Config.h)

**Hardware:**
- `LED_PIN = 8`
- `WIZ_CHANNEL = 1` (ESP-NOW WiFi channel)

**Timing:**
- `DEBOUNCE_MS = 500`
- `AP_TIMEOUT_MS = 600000` (10 min)
- `FADE_UPDATE_MS = 10`
- `IDLE_POLL_MS = 250`

**Power:**
- `WIFI_TX_POWER_DBM = 8`
- `POWER_SAVE_WAKE_INTERVAL = 40` (beacons)
- `POWER_SAVE_WINDOW_MS = 15`

**Defaults:**
- SSID: "WizMote-Config"
- Button: 19 (Device 4)
- Fade: 20
- Levels: 3 (25, 128, 255 PWM = ~10%, 50%, 100%)

## WizMote Protocol

**Implementation:** Based on [jesserockz/wizmote-esphome](https://github.com/jesserockz/wizmote-esphome)

**Packet Structure (minimum 7 bytes):**
```
[0]    program byte (0x91 for ON, 0x81 for others)
[1-4]  sequence number (32-bit, for deduplication)
[5]    unknown
[6]    BUTTON CODE ← read from this fixed position
[7+]   optional data
```

**Critical:** Always read button from byte 6, never scan entire payload (causes false positives when sequence contains button value).

**Common Button Codes:**
- 1 = ON
- 2 = OFF
- 3 = MOON
- 8/9 = Dim -/+
- 16-19 = Device 1-4

## Modifying Code

### Changing Hardware Pin
Edit `Config.h`: `#define LED_PIN <new_pin>`

### Adjusting Default Settings
Edit `Config.h`: `DEFAULT_SSID`, `DEFAULT_BUTTON`, `DEFAULT_FADE_STEP`, `DEFAULT_BRIGHTNESS_LEVELS[]`

### Adding New WizMote Button Support
1. Add constant to `wizmote_protocol.h` (e.g., `#define WIZMOTE_BUTTON_CUSTOM 10`)
2. Add option to `html_template.h` select dropdown
3. Add case to `getButtonName()` in main .ino

### Modifying Web UI
- Edit `html_template.h` for main config page
- Edit `confirmation_template.h` for save confirmation
- Use placeholders: `%SSID%`, `%BUTTON_VALUE%`, `%LEVELS%`, `%FADE%`, `%CURRENT%`
- Always apply `htmlEscape()` to user-supplied values in handlers

### State Access Pattern
```cpp
// ✓ Correct
led.currentLevel = 1;
config.configuredButton = 19;
portal.apActive = true;

// ✗ Wrong (compilation error)
currentLevel = 1;  // No such variable
configuredButton = 19;
```

## NVS Persistence

User settings saved to non-volatile storage (Preferences API):
- Namespace: `"wizmote"`
- Keys: `"ssid"`, `"button"`, `"levels"` (string), `"num_levels"`, `"fade"`
- Loaded in `setup()`, saved in `handleSave()`

## Known Constraints

- Maximum 10 brightness levels (hardware limit: `MAX_LEVELS`)
- Brightness values: 1-100% (mapped linearly to 0-255 PWM)
- Fade speed: 1-255 (lower = slower)
- AP timeout: fixed 10 minutes
- Debounce: fixed 500ms
- ESP-NOW channel must match WizMote (typically channel 1)
