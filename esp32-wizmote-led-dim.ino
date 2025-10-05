// ESP32 + ESP-NOW WizMote
// Simple control of pin 10:
// - Button 4 (code 19) -> Turn on
// - Button OFF (code 2) -> Turn off

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include <esp_bt.h>
#include <esp_pm.h>
#include <esp_netif.h>

// WizMote protocol decoder
#include "wizmote_protocol.h"

// Configuration constants
#include "Config.h"

// ---------- State Structures ----------
// Group related state for better organization and maintainability

struct LEDState {
  uint8_t currentLevel = 0;                      // 0=off, 1-numLevels=active levels
  uint8_t lastUsedLevel = DEFAULT_NUM_LEVELS;    // Last used level before turning off
  uint8_t currentBrightness = 0;                 // Current PWM value
  uint8_t targetBrightness = 0;                  // Target PWM value for fade
};

struct ConfigData {
  uint8_t configuredButton = DEFAULT_BUTTON;     // WizMote button to cycle brightness
  char apSSID[32] = DEFAULT_SSID;                // Access point SSID name
  uint8_t brightnessLevels[MAX_LEVELS];          // PWM values for each level
  uint8_t numLevels = DEFAULT_NUM_LEVELS;        // Current number of levels (1-10)
  uint8_t fadeStep = DEFAULT_FADE_STEP;          // Fade speed (1-255)

  ConfigData() {
    // Initialize default brightness levels
    for (int i = 0; i < DEFAULT_NUM_LEVELS; i++) {
      brightnessLevels[i] = DEFAULT_BRIGHTNESS_LEVELS[i];
    }
  }
};

struct PortalState {
  WebServer server{80};                          // Web server for config portal
  DNSServer dnsServer;                           // DNS server for captive portal
  Preferences preferences;                       // NVS storage
  unsigned long apStartTime = 0;                 // AP start timestamp
  unsigned long lastButtonPress = 0;             // Last button press timestamp (debounce)
  bool apActive = false;                         // Is config portal active?
};

// Global state instances
LEDState led;
ConfigData config;
PortalState portal;

// ---------- Security: HTML Escaping ----------
// Escapes HTML special characters to prevent XSS injection
String htmlEscape(String input) {
  input.replace("&", "&amp;");
  input.replace("<", "&lt;");
  input.replace(">", "&gt;");
  input.replace("\"", "&quot;");
  input.replace("'", "&#39;");
  return input;
}

// ---------- Percent to PWM Conversion ----------
// Converts percentage (0-100) to PWM (0-255)
// User percentages are treated as perceptual brightness, so we map linearly
uint8_t percentToPWM(uint8_t percent) {
  if (percent == 0) return 0;
  if (percent >= 100) return 255;

  // Simple linear mapping: percent → PWM
  // User thinks in perceptual brightness, so 50% = 128 PWM (middle brightness)
  return (uint8_t)((percent * 255) / 100);
}

// Converts PWM value back to percentage
uint8_t pwmToPercent(uint8_t pwm) {
  if (pwm == 0) return 0;
  if (pwm == 255) return 100;

  // Inverse linear mapping: PWM → percent
  return (uint8_t)((pwm * 100) / 255);
}

// ---------- Brightness Levels Parsing ----------
// Parse comma-separated percentage string into PWM array
// Returns: number of levels parsed (0 if none valid)
uint8_t parseBrightnessLevels(String input, uint8_t* outputLevels, uint8_t maxLevels) {
  uint8_t count = 0;
  int startIndex = 0;

  input.trim();
  input += ",";  // Add trailing comma for easier parsing

  for (int i = 0; i < input.length() && count < maxLevels; i++) {
    if (input[i] == ',' || input[i] == ' ') {
      if (i > startIndex) {
        String value = input.substring(startIndex, i);
        value.trim();

        if (value.length() > 0) {
          int percent = value.toInt();

          // Validate percentage (1-100)
          if (percent >= 1 && percent <= 100) {
            outputLevels[count] = percentToPWM(percent);
            count++;
          }
        }
      }
      startIndex = i + 1;
    }
  }

  // If no valid levels, default to 100%
  if (count == 0) {
    outputLevels[0] = percentToPWM(100);
    count = 1;
    Serial.println("WARNING: No valid brightness levels, defaulting to 100%");
  }

  return count;
}

// ---------- Dynamic Connectionless Power Save Management ----------
void updateConnectionlessPowerSave(uint8_t level) {
  if (level == 0) {
    // LED off → Enable WiFi power saving
    esp_wifi_connectionless_module_set_wake_interval(POWER_SAVE_WAKE_INTERVAL);
    esp_now_set_wake_window(POWER_SAVE_WINDOW_MS);
    Serial.println("Connectionless PS enabled (LED off)");
  } else {
    // LED on → Disable for stable PWM
    esp_wifi_connectionless_module_set_wake_interval(0);  // 0 = disabled
    Serial.println("Connectionless PS disabled (LED on)");
  }
}

// HTML templates are now in separate files for easier editing
#include "html_template.h"
#include "confirmation_template.h"

String getButtonName(uint8_t code) {
  switch(code) {
    case 1: return "ON";
    case 3: return "MOON";
    case 8: return "Dim -";
    case 9: return "Dim +";
    case 16: return "Device 1";
    case 17: return "Device 2";
    case 18: return "Device 3";
    case 19: return "Device 4";
    default: return "Unknown";
  }
}

void handleRoot() {
  String html = String(INDEX_HTML);

  // Convert PWM values back to percentages for display
  String levelsString = "";
  for (uint8_t i = 0; i < config.numLevels; i++) {
    if (i > 0) levelsString += ", ";
    levelsString += String(pwmToPercent(config.brightnessLevels[i]));
  }

  // Build current status (escaped for security)
  String currentStatus = "Button " + getButtonName(config.configuredButton) +
                         ", " + String(config.numLevels) + " levels [" + levelsString + "%], Fade " + String(config.fadeStep);

  // Replace all placeholders with current values (HTML-escaped to prevent XSS)
  html.replace("%SSID%", htmlEscape(String(config.apSSID)));
  html.replace("%BUTTON_VALUE%", String(config.configuredButton));
  html.replace("%LEVELS%", levelsString);  // Numbers only, safe
  html.replace("%FADE%", String(config.fadeStep));  // Numbers only, safe
  html.replace("%CURRENT%", htmlEscape(currentStatus));

  portal.server.send(200, "text/html", html);
}

void handleSave() {
  // Validate all required parameters are present
  if (!portal.server.hasArg("ssid") || !portal.server.hasArg("button") ||
      !portal.server.hasArg("levels") || !portal.server.hasArg("fade")) {
    portal.server.send(400, "text/plain", "Missing parameters");
    return;
  }

  // Retrieve values from form
  String newSSID = portal.server.arg("ssid");
  uint8_t newButton = portal.server.arg("button").toInt();
  String levelsInput = portal.server.arg("levels");
  uint8_t newFade = portal.server.arg("fade").toInt();

  // Validate SSID
  if (newSSID.length() == 0 || newSSID.length() > 31) {
    portal.server.send(400, "text/plain", "Invalid SSID length (1-31 chars)");
    return;
  }

  // Validate fade speed
  if (newFade == 0 || newFade > 255) {
    portal.server.send(400, "text/plain", "Fade speed must be 1-255");
    return;
  }

  // Parse brightness levels using shared function
  uint8_t tempLevels[MAX_LEVELS];
  uint8_t tempNumLevels = parseBrightnessLevels(levelsInput, tempLevels, MAX_LEVELS);

  // Update global variables
  newSSID.toCharArray(config.apSSID, 32);
  config.configuredButton = newButton;
  config.numLevels = tempNumLevels;
  for (uint8_t i = 0; i < tempNumLevels; i++) {
    config.brightnessLevels[i] = tempLevels[i];
  }
  config.fadeStep = newFade;

  // Update led.lastUsedLevel if needed
  if (led.lastUsedLevel > config.numLevels) {
    led.lastUsedLevel = config.numLevels;
  }

  // Save to NVS
  portal.preferences.begin("wizmote", false);
  portal.preferences.putString("ssid", newSSID);
  portal.preferences.putUChar("button", newButton);
  portal.preferences.putString("levels", levelsInput);  // Save as percentage string
  portal.preferences.putUChar("num_levels", tempNumLevels);
  portal.preferences.putUChar("fade", newFade);
  portal.preferences.end();

  // Log changes
  Serial.println("=== Configuration Saved ===");
  Serial.print("SSID: "); Serial.println(config.apSSID);
  Serial.print("Button: "); Serial.println(getButtonName(newButton));
  Serial.print("Num Levels: "); Serial.println(config.numLevels);
  Serial.print("Levels (PWM): [");
  for (uint8_t i = 0; i < config.numLevels; i++) {
    if (i > 0) Serial.print(", ");
    Serial.print(config.brightnessLevels[i]);
  }
  Serial.println("]");
  Serial.print("Levels (%%): [");
  for (uint8_t i = 0; i < config.numLevels; i++) {
    if (i > 0) Serial.print(", ");
    Serial.print(pwmToPercent(config.brightnessLevels[i]));
  }
  Serial.println("]");
  Serial.print("Fade: "); Serial.println(newFade);

  // Build brightness display string
  String brightnessDisplay = "";
  for (uint8_t i = 0; i < config.numLevels; i++) {
    if (i > 0) brightnessDisplay += ", ";
    brightnessDisplay += String(pwmToPercent(config.brightnessLevels[i])) + "%";
  }

  // Send confirmation page using template
  String html = String(CONFIRMATION_HTML);
  html.replace("%SSID%", htmlEscape(String(config.apSSID)));
  html.replace("%BUTTON_NAME%", getButtonName(newButton));
  html.replace("%BRIGHTNESS_DISPLAY%", brightnessDisplay);
  html.replace("%config.numLevels%", String(config.numLevels));
  html.replace("%FADE%", String(newFade));
  portal.server.send(200, "text/html", html);
}

void handleApiToggle() {
  // Toggle LED on/off
  if (led.currentLevel == 0) {
    // Turn ON - restore last used level
    led.currentLevel = led.lastUsedLevel;
    led.targetBrightness = config.brightnessLevels[led.currentLevel - 1];
    updateConnectionlessPowerSave(led.currentLevel);
  } else {
    // Turn OFF
    led.currentLevel = 0;
    led.targetBrightness = BRIGHTNESS_OFF;
    updateConnectionlessPowerSave(led.currentLevel);
  }

  // Send JSON response
  String json = "{\"level\":" + String(led.currentLevel) +
                ",\"brightness\":" + String(led.targetBrightness) +
                ",\"percent\":" + String(led.currentLevel > 0 ? pwmToPercent(config.brightnessLevels[led.currentLevel - 1]) : 0) + "}";
  portal.server.send(200, "application/json", json);

  Serial.print("API Toggle - Level: ");
  Serial.println(led.currentLevel);
}

void handleApiNext() {
  // Cycle to next brightness level
  if (led.currentLevel == 0) {
    // If off, turn on to first level
    led.currentLevel = 1;
  } else {
    // Normal cycle
    led.currentLevel++;
    if (led.currentLevel > config.numLevels) {
      led.currentLevel = 1;  // Loop back to first level
    }
  }

  // Update target and last used level
  led.lastUsedLevel = led.currentLevel;
  led.targetBrightness = config.brightnessLevels[led.currentLevel - 1];
  updateConnectionlessPowerSave(led.currentLevel);

  // Send JSON response
  String json = "{\"level\":" + String(led.currentLevel) +
                ",\"brightness\":" + String(led.targetBrightness) +
                ",\"percent\":" + String(pwmToPercent(config.brightnessLevels[led.currentLevel - 1])) + "}";
  portal.server.send(200, "application/json", json);

  Serial.print("API Next - Level: ");
  Serial.print(led.currentLevel);
  Serial.print(" (");
  Serial.print(pwmToPercent(config.brightnessLevels[led.currentLevel - 1]));
  Serial.println("%)");
}

void handleNotFound() {
  // Captive portal: redirect all requests to root
  portal.server.sendHeader("Location", "/", true);
  portal.server.send(302, "text/plain", "");
}

void startConfigPortal() {
  Serial.println("Starting configuration portal...");

  // AP is already configured and started in initEspNow()
  // Just print the info
  Serial.print("AP IP address: ");
  Serial.println(AP_IP);
  Serial.print("SSID: ");
  Serial.println(config.apSSID);
  Serial.print("Channel: ");
  Serial.println(WIZ_CHANNEL);

  // Setup DNS server for captive portal
  portal.dnsServer.start(DNS_PORT, "*", AP_IP);

  // Setup web server routes
  portal.server.on("/", handleRoot);
  portal.server.on("/save", HTTP_POST, handleSave);
  portal.server.on("/api/toggle", handleApiToggle);
  portal.server.on("/api/next", handleApiNext);
  portal.server.onNotFound(handleNotFound);
  portal.server.begin();

  portal.apActive = true;
  portal.apStartTime = millis();
  Serial.println("Config portal started");
}

void stopConfigPortal() {
  Serial.println("Stopping configuration portal...");
  portal.server.stop();
  portal.dnsServer.stop();

  // Switch from APSTA to STA mode (keeps ESP-NOW working)
  esp_wifi_set_mode(WIFI_MODE_STA);

  portal.apActive = false;
  Serial.println("Config portal stopped - AP disabled, ESP-NOW still active");
}

void checkPortalTimeout() {
  if (!portal.apActive) return;

  // Check if any clients connected
  if (WiFi.softAPgetStationNum() > 0) {
    // Client connected, reset timer
    portal.apStartTime = millis();
  } else {
    // No clients, check timeout
    if (millis() - portal.apStartTime > AP_TIMEOUT_MS) {
      stopConfigPortal();
    }
  }
}

// ---------- ESP-NOW Reception Callback ----------
void onEspNowRecv(const esp_now_recv_info *info, const uint8_t *data, int len) {
  // Debounce: ignore presses that are too fast
  unsigned long now = millis();
  if (now - portal.lastButtonPress < DEBOUNCE_MS) {
    return;
  }
  portal.lastButtonPress = now;

  // Parse WizMote packet and extract button code
  uint8_t button;
  if (!parseWizMoteButton(data, len, &button)) {
    return;  // Invalid packet
  }

  // Debug: print payload
  printWizMotePayload(data, len);

  // Process button press
  if (button == config.configuredButton) {  // User-configured button pressed - Cycle between levels
    // Block if a fade is in progress (except for OFF)
    if (led.currentBrightness != led.targetBrightness) {
      return;
    }
    if (led.currentLevel == 0) {
      // If off, restore last used level
      led.currentLevel = led.lastUsedLevel;
    } else {
      // If on, normal cycle
      led.currentLevel++;
      if (led.currentLevel > config.numLevels) {
        led.currentLevel = 1;  // Loop: 1 -> 2 -> 3 -> ... -> 1
      }
    }

    // Save current level
    led.lastUsedLevel = led.currentLevel;

    // Set target based on level (direct array access)
    led.targetBrightness = config.brightnessLevels[led.currentLevel - 1];
    Serial.print("Level ");
    Serial.print(led.currentLevel);
    Serial.print("/");
    Serial.println(config.numLevels);

    // Manage connectionless PS based on state
    updateConnectionlessPowerSave(led.currentLevel);
  }
  else if (button == WIZMOTE_BUTTON_OFF) {  // OFF Button
    // Ignore if already off or turning off
    if (led.currentLevel == 0 && led.targetBrightness == 0) {
      return;
    }
    led.currentLevel = 0;
    led.targetBrightness = BRIGHTNESS_OFF;
    Serial.println("LED OFF");

    // Manage connectionless PS based on state
    updateConnectionlessPowerSave(led.currentLevel);
  }
}

// ---------- ESP-NOW Initialization ----------
bool initEspNow(int channel) {
  // Step 1: Initialize TCP/IP stack
  if (esp_netif_init() != ESP_OK) {
    Serial.println("ERROR: esp_netif_init failed");
    return false;
  }

  // Step 2: Create default event loop (required for async network events)
  if (esp_event_loop_create_default() != ESP_OK) {
    Serial.println("ERROR: esp_event_loop_create_default failed");
    return false;
  }

  // Step 3: Create default WiFi AP interface (CRITICAL - enables DHCP!)
  esp_netif_t* ap_netif = esp_netif_create_default_wifi_ap();
  if (ap_netif == NULL) {
    Serial.println("ERROR: esp_netif_create_default_wifi_ap failed");
    return false;
  }
  Serial.println("WiFi AP netif created successfully");

  // Step 4: Initialize WiFi driver
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  if (esp_wifi_init(&cfg) != ESP_OK) {
    Serial.println("ERROR: esp_wifi_init failed");
    return false;
  }

  // RAM storage only (no flash/NVS)
  if (esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK) {
    Serial.println("ERROR: esp_wifi_set_storage failed");
    return false;
  }

  // AP+Station mode (for captive portal + ESP-NOW)
  if (esp_wifi_set_mode(WIFI_MODE_APSTA) != ESP_OK) {
    Serial.println("ERROR: esp_wifi_set_mode failed");
    return false;
  }

  // Configure AP before starting WiFi
  wifi_config_t ap_config = {};
  strcpy((char*)ap_config.ap.ssid, config.apSSID);
  ap_config.ap.ssid_len = strlen(config.apSSID);
  strcpy((char*)ap_config.ap.password, AP_PASS);
  ap_config.ap.channel = channel;
  ap_config.ap.authmode = WIFI_AUTH_OPEN;
  ap_config.ap.max_connection = 4;
  ap_config.ap.beacon_interval = 100;

  if (esp_wifi_set_config(WIFI_IF_AP, &ap_config) != ESP_OK) {
    Serial.println("ERROR: esp_wifi_set_config failed");
    return false;
  }

  // Start WiFi (AP will now have correct SSID)
  if (esp_wifi_start() != ESP_OK) {
    Serial.println("ERROR: esp_wifi_start failed");
    return false;
  }

  // Configure AP IP address and DHCP server
  esp_netif_dhcps_stop(ap_netif);

  esp_netif_ip_info_t ip_info;
  IP4_ADDR(&ip_info.ip, 192, 168, 4, 1);
  IP4_ADDR(&ip_info.gw, 192, 168, 4, 1);
  IP4_ADDR(&ip_info.netmask, 255, 255, 255, 0);

  if (esp_netif_set_ip_info(ap_netif, &ip_info) != ESP_OK) {
    Serial.println("ERROR: esp_netif_set_ip_info failed");
    return false;
  }

  if (esp_netif_dhcps_start(ap_netif) != ESP_OK) {
    Serial.println("ERROR: DHCP server start failed");
    return false;
  }

  Serial.println("DHCP server started successfully on 192.168.4.1");

  // Set WiFi channel
  if (esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE) != ESP_OK) {
    Serial.println("ERROR: esp_wifi_set_channel failed");
    return false;
  }

  // Initialize ESP-NOW
  if (esp_now_init() != ESP_OK) {
    Serial.println("ERROR: esp_now_init failed");
    return false;
  }

  // Register reception callback
  if (esp_now_register_recv_cb(onEspNowRecv) != ESP_OK) {
    Serial.println("ERROR: esp_now_register_recv_cb failed");
    return false;
  }

  // Connectionless Power Save will be managed dynamically
  // Enabled when LED off, disabled when LED on
  // See updateConnectionlessPowerSave() called in onEspNowRecv()

  Serial.println("ESP-NOW initialized successfully");
  return true;
}

void setup() {
  Serial.begin(115200);
  delay(100);

  // Disable Bluetooth/BLE (saves ~10-15mA)
  btStop();

  // Load saved configuration from NVS
  portal.preferences.begin("wizmote", true);  // Read-only

  // Load SSID (default: "WizMote-Config")
  String savedSSID = portal.preferences.getString("ssid", "WizMote-Config");
  savedSSID.toCharArray(config.apSSID, 32);

  // Load WizMote button (default: Device 4)
  config.configuredButton = portal.preferences.getUChar("button", 19);

  // Load brightness levels from percentage string (default: "10, 50, 100")
  String levelsString = portal.preferences.getString("levels", "10, 50, 100");

  // Parse using shared function
  config.numLevels = parseBrightnessLevels(levelsString, config.brightnessLevels, MAX_LEVELS);

  // Load fade speed (default: 20)
  config.fadeStep = portal.preferences.getUChar("fade", 20);

  portal.preferences.end();

  // Log loaded configuration
  Serial.println("=== Loaded Configuration ===");
  Serial.print("SSID: "); Serial.println(config.apSSID);
  Serial.print("Button: "); Serial.println(getButtonName(config.configuredButton));
  Serial.print("Num Levels: "); Serial.println(config.numLevels);
  Serial.print("Levels (PWM): [");
  for (uint8_t i = 0; i < config.numLevels; i++) {
    if (i > 0) Serial.print(", ");
    Serial.print(config.brightnessLevels[i]);
  }
  Serial.println("]");
  Serial.print("Levels (%%): [");
  for (uint8_t i = 0; i < config.numLevels; i++) {
    if (i > 0) Serial.print(", ");
    Serial.print(pwmToPercent(config.brightnessLevels[i]));
  }
  Serial.println("]");
  Serial.print("Fade speed: "); Serial.println(config.fadeStep);

  // PWM configuration for LED (new ESP32 API)
  ledcAttach(LED_PIN, PWM_FREQ, PWM_RESOLUTION);
  ledcWrite(LED_PIN, 0);  // Start off

  // ESP-NOW initialization (low-level WiFi)
  if (!initEspNow(WIZ_CHANNEL)) {
    Serial.println("ESP-NOW initialization error");
    while (true) { delay(1000); }
  }

  // Reduce WiFi power to limit heat
  esp_wifi_set_max_tx_power(WIFI_TX_POWER_DBM);  // Reduce from 20dBm to save power

  // Power Management: DFS + Auto Light Sleep (saves ~20-30mA)
  esp_pm_config_esp32c3_t pm_config = {
    .max_freq_mhz = 160,          // Max: 160MHz (WiFi optimal)
    .min_freq_mhz = 40,           // Min: 40MHz (CPU idle savings)
    .light_sleep_enable = true    // Auto sleep in delay()
  };
  if (esp_pm_configure(&pm_config) != ESP_OK) {
    Serial.println("Warning: Power Management not configured");
  }

  // Start captive portal for configuration
  startConfigPortal();

  Serial.println("Ready. Waiting for WizMote commands...");
  Serial.print("Channel: ");
  Serial.println(WIZ_CHANNEL);
}

void loop() {
  // Handle captive portal
  if (portal.apActive) {
    portal.dnsServer.processNextRequest();
    portal.server.handleClient();
    checkPortalTimeout();
  }

  // Progressive fade management
  if (led.currentBrightness != led.targetBrightness) {
    if (led.currentBrightness < led.targetBrightness) {
      // Fade up - Protection against uint8_t overflow
      if (led.targetBrightness - led.currentBrightness <= config.fadeStep) {
        // Last step: snap directly to target
        led.currentBrightness = led.targetBrightness;
      } else {
        led.currentBrightness += config.fadeStep;
      }
    } else {
      // Fade down - Protection against uint8_t underflow
      if (led.currentBrightness - led.targetBrightness <= config.fadeStep) {
        // Last step: snap directly to target
        led.currentBrightness = led.targetBrightness;
      } else {
        led.currentBrightness -= config.fadeStep;
      }
    }

    ledcWrite(LED_PIN, led.currentBrightness);
    delay(FADE_UPDATE_MS);  // Active fade: smooth PWM transition
  } else {
    delay(IDLE_POLL_MS);  // Idle: slow down polling to save CPU/power
  }
}
