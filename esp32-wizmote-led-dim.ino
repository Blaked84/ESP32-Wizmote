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

// ---------- Configuration ----------
#define LED_PIN 8
static const int WIZ_CHANNEL = 1;  // Try 1, 6 or 11 if nothing works

// WizMote buttons (customizable via captive portal)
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
uint8_t WIZMOTE_BUTTON_ON = 19;  // Button for power on/cycle levels (loaded from NVS)

// Configurable parameters (loaded from NVS)
char AP_SSID_CONFIG[32] = "WizMote-Config";  // AP SSID name

// PWM Configuration
#define PWM_CHANNEL 0
#define PWM_FREQ 5000
#define PWM_RESOLUTION 8  // 8 bits = 0-255

// Brightness levels (gamma correction for uniform perceptual spacing)
const uint8_t BRIGHTNESS_OFF = 0;  // OFF (special behavior, out of cycle)

// Active levels (button cycle) - Configurable via web interface!
#define MAX_LEVELS 10  // Maximum number of brightness levels
uint8_t BRIGHTNESS_LEVELS[MAX_LEVELS] = {
  25,   // Level 1: ~10% perceptual (Low)
  128,  // Level 2: ~50% perceptual (Medium)
  255   // Level 3: ~100% perceptual (High)
};
uint8_t NUM_LEVELS = 3;  // Current number of levels (1-10)

// State variables
uint8_t currentLevel = 0;           // 0=off, 1-NUM_LEVELS=active levels
uint8_t lastUsedLevel = NUM_LEVELS; // Last used level (default: max level)
uint8_t currentBrightness = 0;      // Current PWM value
uint8_t targetBrightness = 0;       // Target PWM value
uint8_t FADE_STEP = 20;             // Fade speed (configurable via web interface, 1-255)

// Debounce
unsigned long lastButtonPress = 0;
const unsigned long DEBOUNCE_DELAY = 500;  // 500ms between each action

// ---------- Captive Portal Configuration ----------
WebServer server(80);
DNSServer dnsServer;
Preferences preferences;

const char* AP_PASS = "";  // Open network (no password)

// AP IP Configuration
IPAddress apIP(192, 168, 4, 1);
IPAddress gateway(192, 168, 4, 1);
IPAddress subnet(255, 255, 255, 0);

unsigned long apStartTime = 0;
const unsigned long AP_TIMEOUT = 600000;  // 10 minutes
bool apActive = false;
const byte DNS_PORT = 53;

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
    esp_wifi_connectionless_module_set_wake_interval(40);
    esp_now_set_wake_window(15);
    Serial.println("Connectionless PS enabled (LED off)");
  } else {
    // LED on → Disable for stable PWM
    esp_wifi_connectionless_module_set_wake_interval(0);  // 0 = disabled
    Serial.println("Connectionless PS disabled (LED on)");
  }
}

// HTML template is now in separate file for easier editing
#include "html_template.h"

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
  for (uint8_t i = 0; i < NUM_LEVELS; i++) {
    if (i > 0) levelsString += ", ";
    levelsString += String(pwmToPercent(BRIGHTNESS_LEVELS[i]));
  }

  // Build current status (escaped for security)
  String currentStatus = "Button " + getButtonName(WIZMOTE_BUTTON_ON) +
                         ", " + String(NUM_LEVELS) + " levels [" + levelsString + "%], Fade " + String(FADE_STEP);

  // Replace all placeholders with current values (HTML-escaped to prevent XSS)
  html.replace("%SSID%", htmlEscape(String(AP_SSID_CONFIG)));
  html.replace("%BUTTON_VALUE%", String(WIZMOTE_BUTTON_ON));
  html.replace("%LEVELS%", levelsString);  // Numbers only, safe
  html.replace("%FADE%", String(FADE_STEP));  // Numbers only, safe
  html.replace("%CURRENT%", htmlEscape(currentStatus));

  server.send(200, "text/html", html);
}

void handleSave() {
  // Validate all required parameters are present
  if (!server.hasArg("ssid") || !server.hasArg("button") ||
      !server.hasArg("levels") || !server.hasArg("fade")) {
    server.send(400, "text/plain", "Missing parameters");
    return;
  }

  // Retrieve values from form
  String newSSID = server.arg("ssid");
  uint8_t newButton = server.arg("button").toInt();
  String levelsInput = server.arg("levels");
  uint8_t newFade = server.arg("fade").toInt();

  // Validate SSID
  if (newSSID.length() == 0 || newSSID.length() > 31) {
    server.send(400, "text/plain", "Invalid SSID length (1-31 chars)");
    return;
  }

  // Validate fade speed
  if (newFade == 0 || newFade > 255) {
    server.send(400, "text/plain", "Fade speed must be 1-255");
    return;
  }

  // Parse brightness levels using shared function
  uint8_t tempLevels[MAX_LEVELS];
  uint8_t tempNumLevels = parseBrightnessLevels(levelsInput, tempLevels, MAX_LEVELS);

  // Update global variables
  newSSID.toCharArray(AP_SSID_CONFIG, 32);
  WIZMOTE_BUTTON_ON = newButton;
  NUM_LEVELS = tempNumLevels;
  for (uint8_t i = 0; i < tempNumLevels; i++) {
    BRIGHTNESS_LEVELS[i] = tempLevels[i];
  }
  FADE_STEP = newFade;

  // Update lastUsedLevel if needed
  if (lastUsedLevel > NUM_LEVELS) {
    lastUsedLevel = NUM_LEVELS;
  }

  // Save to NVS
  preferences.begin("wizmote", false);
  preferences.putString("ssid", newSSID);
  preferences.putUChar("button", newButton);
  preferences.putString("levels", levelsInput);  // Save as percentage string
  preferences.putUChar("num_levels", tempNumLevels);
  preferences.putUChar("fade", newFade);
  preferences.end();

  // Log changes
  Serial.println("=== Configuration Saved ===");
  Serial.print("SSID: "); Serial.println(AP_SSID_CONFIG);
  Serial.print("Button: "); Serial.println(getButtonName(newButton));
  Serial.print("Num Levels: "); Serial.println(NUM_LEVELS);
  Serial.print("Levels (PWM): [");
  for (uint8_t i = 0; i < NUM_LEVELS; i++) {
    if (i > 0) Serial.print(", ");
    Serial.print(BRIGHTNESS_LEVELS[i]);
  }
  Serial.println("]");
  Serial.print("Levels (%%): [");
  for (uint8_t i = 0; i < NUM_LEVELS; i++) {
    if (i > 0) Serial.print(", ");
    Serial.print(pwmToPercent(BRIGHTNESS_LEVELS[i]));
  }
  Serial.println("]");
  Serial.print("Fade: "); Serial.println(newFade);

  // Build brightness display string
  String brightnessDisplay = "";
  for (uint8_t i = 0; i < NUM_LEVELS; i++) {
    if (i > 0) brightnessDisplay += ", ";
    brightnessDisplay += String(pwmToPercent(BRIGHTNESS_LEVELS[i])) + "%";
  }

  // Send confirmation page
  String html = "<!DOCTYPE html><html><head><meta charset='UTF-8'>";
  html += "<meta name='viewport' content='width=device-width, initial-scale=1'>";
  html += "<meta http-equiv='refresh' content='5;url=/'>";
  html += "<style>body{font-family:Arial;text-align:center;padding:50px;background:#f0f0f0;}";
  html += ".box{background:white;padding:30px;border-radius:10px;max-width:400px;margin:auto;}";
  html += "h1{color:#4CAF50;}</style></head><body><div class='box'>";
  html += "<h1>✅ Configuration Saved!</h1>";
  html += "<p><strong>SSID:</strong> " + String(AP_SSID_CONFIG) + " (restart to apply)</p>";
  html += "<p><strong>Button:</strong> " + getButtonName(newButton) + "</p>";
  html += "<p><strong>Brightness:</strong> " + brightnessDisplay + " (" + String(NUM_LEVELS) + " levels)</p>";
  html += "<p><strong>Fade:</strong> " + String(newFade) + "</p>";
  html += "<p style='color:#888;margin-top:20px;'>Redirecting in 5 seconds...</p>";
  html += "</div></body></html>";
  server.send(200, "text/html", html);
}

void handleApiToggle() {
  // Toggle LED on/off
  if (currentLevel == 0) {
    // Turn ON - restore last used level
    currentLevel = lastUsedLevel;
    targetBrightness = BRIGHTNESS_LEVELS[currentLevel - 1];
    updateConnectionlessPowerSave(currentLevel);
  } else {
    // Turn OFF
    currentLevel = 0;
    targetBrightness = BRIGHTNESS_OFF;
    updateConnectionlessPowerSave(currentLevel);
  }

  // Send JSON response
  String json = "{\"level\":" + String(currentLevel) +
                ",\"brightness\":" + String(targetBrightness) +
                ",\"percent\":" + String(currentLevel > 0 ? pwmToPercent(BRIGHTNESS_LEVELS[currentLevel - 1]) : 0) + "}";
  server.send(200, "application/json", json);

  Serial.print("API Toggle - Level: ");
  Serial.println(currentLevel);
}

void handleApiNext() {
  // Cycle to next brightness level
  if (currentLevel == 0) {
    // If off, turn on to first level
    currentLevel = 1;
  } else {
    // Normal cycle
    currentLevel++;
    if (currentLevel > NUM_LEVELS) {
      currentLevel = 1;  // Loop back to first level
    }
  }

  // Update target and last used level
  lastUsedLevel = currentLevel;
  targetBrightness = BRIGHTNESS_LEVELS[currentLevel - 1];
  updateConnectionlessPowerSave(currentLevel);

  // Send JSON response
  String json = "{\"level\":" + String(currentLevel) +
                ",\"brightness\":" + String(targetBrightness) +
                ",\"percent\":" + String(pwmToPercent(BRIGHTNESS_LEVELS[currentLevel - 1])) + "}";
  server.send(200, "application/json", json);

  Serial.print("API Next - Level: ");
  Serial.print(currentLevel);
  Serial.print(" (");
  Serial.print(pwmToPercent(BRIGHTNESS_LEVELS[currentLevel - 1]));
  Serial.println("%)");
}

void handleNotFound() {
  // Captive portal: redirect all requests to root
  server.sendHeader("Location", "/", true);
  server.send(302, "text/plain", "");
}

void startConfigPortal() {
  Serial.println("Starting configuration portal...");

  // AP is already configured and started in initEspNow()
  // Just print the info
  Serial.print("AP IP address: ");
  Serial.println(apIP);
  Serial.print("SSID: ");
  Serial.println(AP_SSID_CONFIG);
  Serial.print("Channel: ");
  Serial.println(WIZ_CHANNEL);

  // Setup DNS server for captive portal
  dnsServer.start(DNS_PORT, "*", apIP);

  // Setup web server routes
  server.on("/", handleRoot);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/api/toggle", handleApiToggle);
  server.on("/api/next", handleApiNext);
  server.onNotFound(handleNotFound);
  server.begin();

  apActive = true;
  apStartTime = millis();
  Serial.println("Config portal started");
}

void stopConfigPortal() {
  Serial.println("Stopping configuration portal...");
  server.stop();
  dnsServer.stop();

  // Switch from APSTA to STA mode (keeps ESP-NOW working)
  esp_wifi_set_mode(WIFI_MODE_STA);

  apActive = false;
  Serial.println("Config portal stopped - AP disabled, ESP-NOW still active");
}

void checkPortalTimeout() {
  if (!apActive) return;

  // Check if any clients connected
  if (WiFi.softAPgetStationNum() > 0) {
    // Client connected, reset timer
    apStartTime = millis();
  } else {
    // No clients, check timeout
    if (millis() - apStartTime > AP_TIMEOUT) {
      stopConfigPortal();
    }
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

  // Validate WizMote payload length (minimum 7 bytes: program + seq[4] + unknown + button)
  if (len < 7) {
    Serial.println("Invalid WizMote payload length");
    return;
  }

  // Optional: validate program byte (0x91 or 0x81)
  if (data[0] != 0x91 && data[0] != 0x81) {
    Serial.println("Invalid WizMote program byte");
    return;
  }

  // Read button code from FIXED position (byte 6)
  uint8_t button = data[6];

  // Debug: print full payload
  Serial.print("WizMote payload: ");
  for (int i = 0; i < len; i++) {
    Serial.printf("%02X ", data[i]);
  }
  Serial.printf("→ button=%d\n", button);

  // Process button press
  if (button == WIZMOTE_BUTTON_ON) {  // ON Button - Cycle between levels
    // Block if a fade is in progress (except for OFF)
    if (currentBrightness != targetBrightness) {
      return;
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
  }
  else if (button == 2) {  // OFF Button
    // Ignore if already off or turning off
    if (currentLevel == 0 && targetBrightness == 0) {
      return;
    }
    currentLevel = 0;
    targetBrightness = BRIGHTNESS_OFF;
    Serial.println("LED OFF");

    // Manage connectionless PS based on state
    updateConnectionlessPowerSave(currentLevel);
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
  strcpy((char*)ap_config.ap.ssid, AP_SSID_CONFIG);
  ap_config.ap.ssid_len = strlen(AP_SSID_CONFIG);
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
  preferences.begin("wizmote", true);  // Read-only

  // Load SSID (default: "WizMote-Config")
  String savedSSID = preferences.getString("ssid", "WizMote-Config");
  savedSSID.toCharArray(AP_SSID_CONFIG, 32);

  // Load WizMote button (default: Device 4)
  WIZMOTE_BUTTON_ON = preferences.getUChar("button", 19);

  // Load brightness levels from percentage string (default: "10, 50, 100")
  String levelsString = preferences.getString("levels", "10, 50, 100");

  // Parse using shared function
  NUM_LEVELS = parseBrightnessLevels(levelsString, BRIGHTNESS_LEVELS, MAX_LEVELS);

  // Load fade speed (default: 20)
  FADE_STEP = preferences.getUChar("fade", 20);

  preferences.end();

  // Log loaded configuration
  Serial.println("=== Loaded Configuration ===");
  Serial.print("SSID: "); Serial.println(AP_SSID_CONFIG);
  Serial.print("Button: "); Serial.println(getButtonName(WIZMOTE_BUTTON_ON));
  Serial.print("Num Levels: "); Serial.println(NUM_LEVELS);
  Serial.print("Levels (PWM): [");
  for (uint8_t i = 0; i < NUM_LEVELS; i++) {
    if (i > 0) Serial.print(", ");
    Serial.print(BRIGHTNESS_LEVELS[i]);
  }
  Serial.println("]");
  Serial.print("Levels (%%): [");
  for (uint8_t i = 0; i < NUM_LEVELS; i++) {
    if (i > 0) Serial.print(", ");
    Serial.print(pwmToPercent(BRIGHTNESS_LEVELS[i]));
  }
  Serial.println("]");
  Serial.print("Fade speed: "); Serial.println(FADE_STEP);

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

  // Start captive portal for configuration
  startConfigPortal();

  Serial.println("Ready. Waiting for WizMote commands...");
  Serial.print("Channel: ");
  Serial.println(WIZ_CHANNEL);
}

void loop() {
  // Handle captive portal
  if (apActive) {
    dnsServer.processNextRequest();
    server.handleClient();
    checkPortalTimeout();
  }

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
