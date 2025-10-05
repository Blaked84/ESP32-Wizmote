# ESP32 WizMote LED Controller

A wireless LED brightness controller for ESP32 using the WizMote remote control via ESP-NOW protocol.

## Features

- Control LED brightness with WizMote remote
- Customizable brightness levels (1-10 levels)
- Smooth fade transitions
- WiFi captive portal for easy configuration
- Power-optimized for battery operation

## Hardware Requirements

- **ESP32-C3** (or any ESP32-compatible board)
- **WizMote** remote control
- LED or PWM-compatible circuit connected to **GPIO 8**

## Installation

### Prerequisites

- Arduino IDE with ESP32 board support installed
- Or PlatformIO with ESP32 platform

### Required Libraries

All libraries are included with ESP32 board support:
- WiFi
- WebServer
- DNSServer
- Preferences
- esp_wifi
- esp_now

### Upload

1. Open `esp32-wizmote-led-dim.ino` in Arduino IDE
2. Select your ESP32 board (e.g., "ESP32-C3 Dev Module")
3. Select the correct COM port
4. Click Upload

## Usage

### Initial Setup

1. **Power on** the ESP32
2. **Connect** to the WiFi access point named `WizMote-Config` (default)
3. **Open** your browser - the captive portal should open automatically
4. **Configure:**
   - Access Point name (optional)
   - WizMote button to use for control (ON, MOON, Device 1-4, etc.)
   - Brightness levels as percentages (e.g., `10, 50, 100`)
   - Fade speed (1-255, lower = slower)
5. **Test** your configuration with the on-screen buttons
6. **Save** - the ESP32 will restart with your settings

### Daily Use

- **Press configured button** on WizMote to cycle through brightness levels
- **Press OFF button** to turn LED off
- Configuration portal closes automatically after 10 minutes of inactivity

## Configuration

The captive portal allows you to customize:

| Setting | Description | Example |
|---------|-------------|---------|
| SSID Name | WiFi access point name | `WizMote-Config` |
| Control Button | WizMote button for brightness control | Device 4 |
| Brightness Levels | Comma-separated percentages (1-10 levels) | `5, 20, 50, 100` |
| Fade Speed | Transition speed (1=slowest, 255=fastest) | `20` |

Settings are saved to non-volatile memory and persist across reboots.

## Credits

- WizMote protocol implementation based on [jesserockz/wizmote-esphome](https://github.com/jesserockz/wizmote-esphome)

## License

MIT License
