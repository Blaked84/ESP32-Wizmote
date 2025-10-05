// ESP32 + ESP-NOW WizMote
// Simple control of pin 10:
// - Button 4 (code 19) -> Turn on
// - Button OFF (code 2) -> Turn off

#include <Arduino.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include <esp_bt.h>
#include <esp_pm.h>

// ---------- Configuration ----------
#define LED_PIN 10
static const int WIZ_CHANNEL = 1;  // Try 1, 6 or 11 if nothing works

// WizMote buttons (customizable)
// Available codes:
//   1  = ON
//   2  = OFF (used for turn off)
//   3  = MOON
//   8  = Dim -
//   9  = Dim +
//   16 = Device 1
//   17 = Device 2
//   18 = Device 3
//   19 = Device 4
const uint8_t WIZMOTE_BUTTON_ON = 19;  // Button for power on/cycle levels

// PWM Configuration
#define PWM_CHANNEL 0
#define PWM_FREQ 5000
#define PWM_RESOLUTION 8  // 8 bits = 0-255

// Brightness levels (gamma correction for uniform perceptual spacing)
const uint8_t BRIGHTNESS_OFF = 0;  // OFF (special behavior, out of cycle)

// Active levels (button cycle) - Easy to customize!
const uint8_t BRIGHTNESS_LEVELS[] = {
  25,   // Level 1: ~10% perceptual (Low)
  128,  // Level 2: ~50% perceptual (Medium)
  255   // Level 3: ~100% perceptual (High)
};
const uint8_t NUM_LEVELS = sizeof(BRIGHTNESS_LEVELS) / sizeof(BRIGHTNESS_LEVELS[0]);

// State variables
uint8_t currentLevel = 0;           // 0=off, 1-NUM_LEVELS=active levels
uint8_t lastUsedLevel = NUM_LEVELS; // Last used level (default: max level)
uint8_t currentBrightness = 0;      // Current PWM value
uint8_t targetBrightness = 0;       // Target PWM value
const uint8_t FADE_STEP = 5;        // Fade speed

// Debounce
unsigned long lastButtonPress = 0;
const unsigned long DEBOUNCE_DELAY = 500;  // 500ms between each action

// ---------- Dynamic Connectionless Power Save Management ----------
void updateConnectionlessPowerSave(uint8_t level) {
  if (level == 0) {
    // LED off → Enable WiFi power saving
    esp_wifi_connectionless_module_set_wake_interval(40);
    esp_now_set_wake_window(15);
    Serial.println("Connectionless PS enabled (LED off)");
  } else {
    // LED on → Disable for stable PWM
    esp_wifi_connectionless_module_set_wake_interval(0);  // 0 = disabled
    Serial.println("Connectionless PS disabled (LED on)");
  }
}

// ---------- ESP-NOW Reception Callback ----------
void onEspNowRecv(const esp_now_recv_info *info, const uint8_t *data, int len) {
  // Debounce: ignore presses that are too fast
  unsigned long now = millis();
  if (now - lastButtonPress < DEBOUNCE_DELAY) {
    return;
  }
  lastButtonPress = now;

  // Search for button codes in the payload
  for (int i = 0; i < len; i++) {
    if (data[i] == WIZMOTE_BUTTON_ON) {  // ON Button - Cycle between levels
      // Block if a fade is in progress (except for OFF)
      if (currentBrightness != targetBrightness) {
        break;
      }
      if (currentLevel == 0) {
        // If off, restore last used level
        currentLevel = lastUsedLevel;
      } else {
        // If on, normal cycle
        currentLevel++;
        if (currentLevel > NUM_LEVELS) {
          currentLevel = 1;  // Loop: 1 -> 2 -> 3 -> ... -> 1
        }
      }

      // Save current level
      lastUsedLevel = currentLevel;

      // Set target based on level (direct array access)
      targetBrightness = BRIGHTNESS_LEVELS[currentLevel - 1];
      Serial.print("Level ");
      Serial.print(currentLevel);
      Serial.print("/");
      Serial.println(NUM_LEVELS);

      // Manage connectionless PS based on state
      updateConnectionlessPowerSave(currentLevel);

      break;  // Exit loop after processing button
    }
    else if (data[i] == 2) {  // OFF Button
      // Ignore if already off or turning off
      if (currentLevel == 0 && targetBrightness == 0) {
        break;
      }
      currentLevel = 0;
      targetBrightness = BRIGHTNESS_OFF;
      Serial.println("LED OFF");

      // Manage connectionless PS based on state
      updateConnectionlessPowerSave(currentLevel);

      break;  // Exit loop after processing OFF button
    }
  }
}

// ---------- ESP-NOW Initialization ----------
bool initEspNow(int channel) {
  // Low-level WiFi initialization (avoids Arduino WiFi conflict)
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  if (esp_wifi_init(&cfg) != ESP_OK) {
    return false;
  }

  // RAM storage only (no flash/NVS)
  if (esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK) {
    return false;
  }

  // Station mode
  if (esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK) {
    return false;
  }

  // Start WiFi
  if (esp_wifi_start() != ESP_OK) {
    return false;
  }

  // Set WiFi channel
  if (esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE) != ESP_OK) {
    return false;
  }

  // Initialize ESP-NOW
  if (esp_now_init() != ESP_OK) {
    return false;
  }

  // Register reception callback
  if (esp_now_register_recv_cb(onEspNowRecv) != ESP_OK) {
    return false;
  }

  // Connectionless Power Save will be managed dynamically
  // Enabled when LED off, disabled when LED on
  // See updateConnectionlessPowerSave() called in onEspNowRecv()

  return true;
}

void setup() {
  Serial.begin(115200);
  delay(100);

  // Disable Bluetooth/BLE (saves ~10-15mA)
  btStop();

  // PWM configuration for LED (new ESP32 API)
  ledcAttach(LED_PIN, PWM_FREQ, PWM_RESOLUTION);
  ledcWrite(LED_PIN, 0);  // Start off

  // ESP-NOW initialization (low-level WiFi)
  if (!initEspNow(WIZ_CHANNEL)) {
    Serial.println("ESP-NOW initialization error");
    while (true) { delay(1000); }
  }

  // Reduce WiFi power to limit heat
  esp_wifi_set_max_tx_power(8);  // Reduce from 20dBm to 8dBm

  // Power Management: DFS + Auto Light Sleep (saves ~20-30mA)
  esp_pm_config_esp32c3_t pm_config = {
    .max_freq_mhz = 160,          // Max: 160MHz (WiFi optimal)
    .min_freq_mhz = 40,           // Min: 40MHz (CPU idle savings)
    .light_sleep_enable = true    // Auto sleep in delay()
  };
  if (esp_pm_configure(&pm_config) != ESP_OK) {
    Serial.println("Warning: Power Management not configured");
  }

  Serial.println("Ready. Waiting for WizMote commands...");
  Serial.print("Channel: ");
  Serial.println(WIZ_CHANNEL);
}

void loop() {
  // Progressive fade management
  if (currentBrightness != targetBrightness) {
    if (currentBrightness < targetBrightness) {
      // Fade up - Protection against uint8_t overflow
      if (targetBrightness - currentBrightness <= FADE_STEP) {
        // Last step: snap directly to target
        currentBrightness = targetBrightness;
      } else {
        currentBrightness += FADE_STEP;
      }
    } else {
      // Fade down - Protection against uint8_t underflow
      if (currentBrightness - targetBrightness <= FADE_STEP) {
        // Last step: snap directly to target
        currentBrightness = targetBrightness;
      } else {
        currentBrightness -= FADE_STEP;
      }
    }

    ledcWrite(LED_PIN, currentBrightness);
    delay(10);  // Active fade: 10ms for smooth transition
  } else {
    delay(250);  // Idle: slow down to 4Hz to save CPU/power
  }
}
