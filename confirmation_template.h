// ---------- Confirmation Page Template ----------
// HTML template for configuration save confirmation
// Placeholders: %SSID%, %BUTTON_NAME%, %BRIGHTNESS_DISPLAY%, %NUM_LEVELS%, %FADE%

#ifndef CONFIRMATION_TEMPLATE_H
#define CONFIRMATION_TEMPLATE_H

const char CONFIRMATION_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <meta http-equiv="refresh" content="5;url=/">
  <style>
    body { font-family: Arial; text-align: center; padding: 50px; background: #f0f0f0; }
    .box { background: white; padding: 30px; border-radius: 10px; max-width: 400px; margin: auto; }
    h1 { color: #4CAF50; }
  </style>
</head>
<body>
  <div class="box">
    <h1>✅ Configuration Saved!</h1>
    <p><strong>SSID:</strong> %SSID% (restart to apply)</p>
    <p><strong>Button:</strong> %BUTTON_NAME%</p>
    <p><strong>Brightness:</strong> %BRIGHTNESS_DISPLAY% (%NUM_LEVELS% levels)</p>
    <p><strong>Fade:</strong> %FADE%</p>
    <p style="color:#888; margin-top:20px;">Redirecting in 5 seconds...</p>
  </div>
</body>
</html>
)rawliteral";

#endif
