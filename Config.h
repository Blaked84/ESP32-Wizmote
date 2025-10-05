// ---------- Configuration ----------
// Central configuration file for ESP32 WizMote LED Controller
// All constants, defaults, and pin assignments

#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>
#include <IPAddress.h>

// ---------- Hardware Configuration ----------
#define LED_PIN 8
static const int WIZ_CHANNEL = 1;  // ESP-NOW WiFi channel (1, 6, or 11)

// ---------- PWM Configuration ----------
#define PWM_CHANNEL 0
#define PWM_FREQ 5000
#define PWM_RESOLUTION 8  // 8 bits = 0-255

// ---------- Brightness Levels ----------
const uint8_t BRIGHTNESS_OFF = 0;  // OFF (special behavior, out of cycle)
#define MAX_LEVELS 10  // Maximum number of brightness levels

// ---------- Timing Constants (milliseconds) ----------
constexpr unsigned long DEBOUNCE_MS = 500;           // Button debounce delay
constexpr unsigned long AP_TIMEOUT_MS = 600000;      // Captive portal timeout (10 minutes)
constexpr unsigned long FADE_UPDATE_MS = 10;         // PWM fade update interval
constexpr unsigned long IDLE_POLL_MS = 250;          // Main loop idle polling interval

// ---------- WiFi Power Management ----------
constexpr int8_t WIFI_TX_POWER_DBM = 8;              // Reduced TX power to limit heat (default: 20)
constexpr uint8_t POWER_SAVE_WAKE_INTERVAL = 40;    // Wake every N beacons (connectionless PS)
constexpr uint8_t POWER_SAVE_WINDOW_MS = 15;        // Stay awake for N ms to receive ESP-NOW

// ---------- Network Configuration ----------
const char* AP_PASS = "";  // Open network (no password)
const byte DNS_PORT = 53;

// AP IP Configuration
const IPAddress AP_IP(192, 168, 4, 1);
const IPAddress AP_GATEWAY(192, 168, 4, 1);
const IPAddress AP_SUBNET(255, 255, 255, 0);

// ---------- Default Values ----------
#define DEFAULT_SSID "WizMote-Config"
#define DEFAULT_BUTTON 19        // Device 4
#define DEFAULT_FADE_STEP 20     // Moderate fade speed
#define DEFAULT_NUM_LEVELS 3

// Default brightness levels (PWM values)
const uint8_t DEFAULT_BRIGHTNESS_LEVELS[DEFAULT_NUM_LEVELS] = {
  25,   // Level 1: ~10% perceptual (Low)
  128,  // Level 2: ~50% perceptual (Medium)
  255   // Level 3: ~100% perceptual (High)
};

#endif
