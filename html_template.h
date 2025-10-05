// ---------- Captive Portal Web Interface ----------
// HTML template stored in PROGMEM (flash memory)
// Placeholders: %SSID%, %BUTTON_VALUE%, %LEVELS%, %FADE%, %CURRENT%

#ifndef HTML_TEMPLATE_H
#define HTML_TEMPLATE_H

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <title>WizMote Configuration</title>
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <style>
    body { font-family: Arial; margin: 20px; background: #f0f0f0; }
    .container { max-width: 500px; margin: auto; background: white; padding: 20px; border-radius: 10px; }
    h1 { color: #333; margin-bottom: 5px; }
    h2 { color: #666; font-size: 18px; margin-top: 20px; margin-bottom: 10px; border-bottom: 2px solid #4CAF50; padding-bottom: 5px; }
    label { display: block; margin-top: 10px; font-weight: bold; color: #555; }
    input, select { width: 100%; padding: 8px; margin-top: 5px; font-size: 14px; border: 1px solid #ddd; border-radius: 4px; box-sizing: border-box; }
    button { width: 100%; padding: 12px; margin: 20px 0 10px 0; font-size: 16px; background: #4CAF50; color: white; border: none; cursor: pointer; border-radius: 5px; }
    button:hover { background: #45a049; }
    .info { background: #e3f2fd; padding: 10px; border-radius: 5px; margin-top: 20px; font-size: 14px; }
    .hint { font-size: 12px; color: #888; margin-top: 3px; }
    .brightness-group { display: flex; gap: 10px; margin-top: 5px; }
    .brightness-group > div { flex: 1; }
    .brightness-group input { width: 100%; }
  </style>
</head>
<body>
  <div class="container">
    <h1>🎛️ WizMote LED Control</h1>
    <form action="/save" method="POST">

      <h2>WiFi Access Point</h2>
      <label for="ssid">SSID Name</label>
      <input type="text" id="ssid" name="ssid" value="%SSID%" maxlength="31" required>
      <div class="hint">Access point name (requires restart to apply)</div>

      <h2>WizMote Button</h2>
      <label for="button">Control Button</label>
      <select id="button" name="button">
        <option value="1">ON</option>
        <option value="3">MOON</option>
        <option value="8">Dim -</option>
        <option value="9">Dim +</option>
        <option value="16">Device 1</option>
        <option value="17">Device 2</option>
        <option value="18">Device 3</option>
        <option value="19">Device 4</option>
      </select>
      <div class="hint">Button to cycle brightness levels</div>

      <h2>Brightness Levels (%)</h2>
      <label for="levels">Brightness Percentages</label>
      <input type="text" id="levels" name="levels" value="%LEVELS%" placeholder="10, 50, 100" pattern="^\s*\d{1,3}(\s*,\s*\d{1,3})*\s*$">
      <div class="hint">Comma-separated percentages (1-100%), max 10 levels. Leave empty for default 100%. Example: 5,20,50,100</div>

      <h2>Fade Effect</h2>
      <label for="fade">Fade Speed (1-255)</label>
      <input type="number" id="fade" name="fade" value="%FADE%" min="1" max="255" required>
      <div class="hint">PWM step per 10ms. Lower = slower (recommended: 20-50, default: 20)</div>

      <h2>Test Controls</h2>
      <div style="display:flex; gap:10px; margin-top:10px;">
        <button type="button" onclick="togglePower()" style="flex:1; background:#FF5722;">🔌 ON/OFF</button>
        <button type="button" onclick="nextLevel()" style="flex:1; background:#2196F3;">⬆️ Next Level</button>
      </div>
      <div id="testStatus" style="margin-top:10px; padding:10px; background:#fff3cd; border-radius:5px; font-size:14px; display:none;"></div>

      <button type="submit">💾 Save Configuration</button>
    </form>
    <div class="info">
      <strong>Current:</strong> %CURRENT%<br>
      <strong>Status:</strong> AP will close after 10 minutes of inactivity
    </div>
  </div>
  <script>
    // Set selected button option on page load
    document.getElementById('button').value = '%BUTTON_VALUE%';

    // Test control functions
    function showStatus(message, isError) {
      const status = document.getElementById('testStatus');
      status.textContent = message;
      status.style.display = 'block';
      status.style.background = isError ? '#f8d7da' : '#d1ecf1';
      status.style.color = isError ? '#721c24' : '#0c5460';
      setTimeout(() => { status.style.display = 'none'; }, 3000);
    }

    function togglePower() {
      fetch('/api/toggle')
        .then(res => res.json())
        .then(data => {
          const state = data.level === 0 ? 'OFF' : 'ON';
          showStatus('LED ' + state + ' (Level ' + data.level + ', ' + data.percent + '%)', false);
        })
        .catch(err => showStatus('Error: ' + err, true));
    }

    function nextLevel() {
      fetch('/api/next')
        .then(res => res.json())
        .then(data => {
          showStatus('Level ' + data.level + ' (' + data.percent + '% brightness)', false);
        })
        .catch(err => showStatus('Error: ' + err, true));
    }
  </script>
</body>
</html>
)rawliteral";

#endif
