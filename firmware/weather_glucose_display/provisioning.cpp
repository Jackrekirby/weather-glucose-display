#include "display_log.h"
#include <Arduino.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_system.h>
#include <math.h>
#include <stdlib.h>
#include "provisioning.h"
#include "screen.h"
#include "display_config.h"

static const IPAddress PORTAL_IP(192, 168, 4, 1);
static const char* PORTAL_URL = "http://192.168.4.1/";
static const char PASSWORD_ALPHABET[] = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789";
static DNSServer dnsServer;
static WebServer webServer(80);
static bool portalRunning = false;
static bool routesConfigured = false;
static String setupSsid;
static String setupPassword;

static String htmlEscape(const String& value) {
  String escaped;
  escaped.reserve(value.length() + 8);
  for (size_t i = 0; i < value.length(); ++i) {
    switch (value[i]) {
      case '&': escaped += F("&amp;"); break;
      case '<': escaped += F("&lt;"); break;
      case '>': escaped += F("&gt;"); break;
      case '"': escaped += F("&quot;"); break;
      case '\'': escaped += F("&#39;"); break;
      default: escaped += value[i]; break;
    }
  }
  return escaped;
}

static void appendNumberField(String& page, const char* label, const char* name,
                              uint32_t value, uint16_t minimum, uint16_t maximum) {
  page += F("<label>");
  page += label;
  page += F(" <input type=number name=");
  page += name;
  page += F(" min=");
  page += minimum;
  page += F(" max=");
  page += maximum;
  page += F(" value=");
  page += value;
  page += F("></label>");
}

static String makePage(const String& message = String()) {
  const DisplayConfig config = getDisplayConfig();
  const DisplaySettings display = getDisplaySettings();
  String page;
  page.reserve(3600);
  page += F("<!doctype html><meta name=viewport content=\"width=device-width,initial-scale=1\"><meta charset=utf-8><title>Display setup</title><style>body{font:16px system-ui;max-width:520px;margin:1rem auto;padding:0 1rem}label{display:block;margin:.7rem 0}input{font:inherit;padding:.4rem;max-width:100%}input[type=number]{width:6rem}button{font:inherit;padding:.7rem;margin:.5rem 0}</style><h1>Weather and glucose display</h1><p>Settings stay on this device; they are not sent to GitHub or a cloud service.</p>");
  if (message.length()) {
    page += F("<p><b>");
    page += htmlEscape(message);
    page += F("</b></p>");
  }
  page += F("<form method=post action=/save><h2>Internet</h2><label>Wi-Fi network <input id=wifi_ssid name=wifi_ssid maxlength=32 value=\"");
  page += htmlEscape(config.wifiSsid);
  page += F("\"></label><label>Wi-Fi password <input id=wifi_password name=wifi_password type=password maxlength=63 autocomplete=new-password placeholder=\"Saved password kept when blank\"><button type=button onclick=\"togglePassword('wifi_password',this)\">Show</button></label><label><input id=open_wifi name=open_wifi type=checkbox value=1> Open network</label><h2>LibreLinkUp</h2><label>Account email <input id=libre_email name=libre_email type=email maxlength=128 value=\"");
  page += htmlEscape(config.libreEmail);
  page += F("\"></label><label>Account password <input id=libre_password name=libre_password type=password maxlength=128 autocomplete=new-password placeholder=\"Saved password kept when blank\"><button type=button onclick=\"togglePassword('libre_password',this)\">Show</button></label><label>API base URL <input name=libre_base_url type=url maxlength=100 required value=\"");
  page += htmlEscape(config.libreBaseUrl);
  page += F("\"></label><small>Examples: https://api-eu.libreview.io · https://api-us.libreview.io</small><h2>Weather location</h2><p>Enter decimal coordinates. GPS autofill requires HTTPS; this local setup page uses HTTP. Copy coordinates from your map app.</p><label>Latitude <input name=weather_lat type=number min=-90 max=90 step=any required value=\"");
  if (config.hasWeatherLocation) page += String(config.weatherLatitude, 6);
  page += F("\"></label><label>Longitude <input name=weather_lon type=number min=-180 max=180 step=any required value=\"");
  if (config.hasWeatherLocation) page += String(config.weatherLongitude, 6);
  page += F("\"></label><label>Weather timezone <input id=weather_timezone name=weather_timezone maxlength=64 required value=\"");
  page += htmlEscape(config.weatherTimezone);
  page += F("\"></label><small>Filled from the phone's timezone when available.</small><h2>Screen and LED</h2><small>VCOMH choices: 0, 32, 48, 64. Precharge phases: 1–15.</small>");
  appendNumberField(page, "Active contrast", "ac", display.activeContrast, 0, 255);
  appendNumberField(page, "Active VCOMH", "av", display.activeVcomh, 0, 64);
  appendNumberField(page, "Active phase 1", "ap1", display.activePhase1, 1, 15);
  appendNumberField(page, "Active phase 2", "ap2", display.activePhase2, 1, 15);
  appendNumberField(page, "Dim contrast", "dc", display.dimContrast, 0, 255);
  appendNumberField(page, "Dim VCOMH", "dv", display.dimVcomh, 0, 64);
  appendNumberField(page, "Dim phase 1", "dp1", display.dimPhase1, 1, 15);
  appendNumberField(page, "Dim phase 2", "dp2", display.dimPhase2, 1, 15);
  appendNumberField(page, "Active LED brightness", "lb", display.ledActiveBrightness, 0, 255);
  appendNumberField(page, "Dim LED brightness", "ldb", display.ledDimBrightness, 0, 255);
  appendNumberField(page, "Active LED duty", "la", display.ledActiveDuty, 0, 255);
  appendNumberField(page, "Dim LED duty", "ld", display.ledDimDuty, 0, 255);
  const uint32_t dimSeconds = display.dimAfterSeconds == UINT32_MAX ? 0 : display.dimAfterSeconds;
  appendNumberField(page, "Dim after seconds (0 = always dim)", "dim", dimSeconds, 0, 300);
  page += display.dimAfterSeconds == UINT32_MAX
    ? F("<label><input type=checkbox name=never_dim value=1 checked> Never dim</label>")
    : F("<label><input type=checkbox name=never_dim value=1> Never dim</label>");
  page += F("<button type=submit>Save and restart</button><button type=submit name=reset_display value=1>Reset screen and LED defaults</button></form><p>After saving, the device restarts.</p><script>function togglePassword(id,b){var p=document.getElementById(id);p.type=p.type==='password'?'text':'password';b.textContent=p.type==='password'?'Show':'Hide'}(function(){var t=document.getElementById('weather_timezone');if(!t.value&&window.Intl){t.value=Intl.DateTimeFormat().resolvedOptions().timeZone||''}})()</script></html>");
  return page;
}

static void handleRoot() {
  webServer.send(200, "text/html; charset=utf-8", makePage());
}

static bool validBaseUrl(const String& value) {
  if (!value.startsWith("https://") || value.length() <= 8 || value.length() > 100) return false;
  bool hasHostCharacter = false;
  for (size_t i = 8; i < value.length(); ++i) {
    const char c = value[i];
    const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
      (c >= '0' && c <= '9') || c == '.' || c == '-' || c == ':';
    if (!allowed) return false;
    hasHostCharacter = true;
  }
  return hasHostCharacter;
}

static bool parseCoordinate(const char* name, float minimum, float maximum, float& result) {
  if (!webServer.hasArg(name)) return false;
  const String text = webServer.arg(name);
  if (!text.length() || text.length() > 24) return false;
  char* end = nullptr;
  const float value = strtof(text.c_str(), &end);
  if (end != text.c_str() + text.length() || !isfinite(value) ||
      value < minimum || value > maximum) return false;
  result = value;
  return true;
}

static bool validTimezone(const String& timezone) {
  if (!timezone.length() || timezone.length() > 64 || timezone[0] == '/') return false;
  for (size_t i = 0; i < timezone.length(); ++i) {
    const char c = timezone[i];
    const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
      (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '+' || c == '/';
    if (!allowed) return false;
    if (c == '/' && i + 1 < timezone.length() && timezone[i + 1] == '/') return false;
  }
  return true;
}

static bool parseFormNumber(const char* name, uint32_t maximum, uint32_t& result) {
  if (!webServer.hasArg(name)) return false;
  const String text = webServer.arg(name);
  if (!text.length() || text.length() > 10) return false;
  uint32_t value = 0;
  for (size_t i = 0; i < text.length(); ++i) {
    if (text[i] < '0' || text[i] > '9') return false;
    value = value * 10 + (uint32_t)(text[i] - '0');
    if (value > maximum) return false;
  }
  result = value;
  return true;
}

static bool readByteField(const char* name, uint32_t maximum, uint8_t& result) {
  uint32_t value;
  if (!parseFormNumber(name, maximum, value)) return false;
  result = (uint8_t)value;
  return true;
}

static bool readDisplaySettings(DisplaySettings& settings) {
  if (!readByteField("ac", 255, settings.activeContrast) ||
      !readByteField("av", 64, settings.activeVcomh) ||
      !readByteField("ap1", 15, settings.activePhase1) ||
      !readByteField("ap2", 15, settings.activePhase2) ||
      !readByteField("dc", 255, settings.dimContrast) ||
      !readByteField("dv", 64, settings.dimVcomh) ||
      !readByteField("dp1", 15, settings.dimPhase1) ||
      !readByteField("dp2", 15, settings.dimPhase2) ||
      !readByteField("lb", 255, settings.ledActiveBrightness) ||
      !readByteField("ldb", 255, settings.ledDimBrightness) ||
      !readByteField("la", 255, settings.ledActiveDuty) ||
      !readByteField("ld", 255, settings.ledDimDuty)) return false;
  uint32_t value;
  if (!parseFormNumber("dim", 300, value)) return false;
  settings.dimAfterSeconds = webServer.hasArg("never_dim") ? UINT32_MAX : value;
  return true;
}

static void handleSave() {
  DisplayConfig next = getDisplayConfig();
  const String ssid = webServer.arg("wifi_ssid");
  const String wifiPassword = webServer.arg("wifi_password");
  const String libreEmail = webServer.arg("libre_email");
  const String librePassword = webServer.arg("libre_password");
  const String baseUrl = webServer.arg("libre_base_url");
  const String weatherTimezone = webServer.arg("weather_timezone");
  const bool openWifi = webServer.hasArg("open_wifi");

  if (!webServer.hasArg("wifi_ssid") || ssid.length() == 0 || ssid.length() > 32) {
    webServer.send(400, "text/html; charset=utf-8", makePage("Enter a Wi-Fi network name (up to 32 characters)."));
    return;
  }
  if (wifiPassword.length() > 63) {
    webServer.send(400, "text/html; charset=utf-8", makePage("The Wi-Fi password must be 63 characters or fewer."));
    return;
  }
  if (openWifi) {
    next.wifiSsid = ssid;
    next.wifiPassword = "";
  } else if (wifiPassword.length()) {
    next.wifiSsid = ssid;
    next.wifiPassword = wifiPassword;
  } else {
    if (ssid != next.wifiSsid) {
      webServer.send(400, "text/html; charset=utf-8", makePage("Enter the password for the new Wi-Fi network, or select the open-network option."));
      return;
    }
    next.wifiSsid = ssid;
  }

  if (libreEmail.length() > 128 || librePassword.length() > 128) {
    webServer.send(400, "text/html; charset=utf-8", makePage("LibreLinkUp fields are too long."));
    return;
  }
  if (libreEmail.length() && libreEmail != next.libreEmail && !librePassword.length()) {
    webServer.send(400, "text/html; charset=utf-8", makePage("Enter the password when changing the LibreLinkUp account email."));
    return;
  }
  if (libreEmail.length()) next.libreEmail = libreEmail;
  if (librePassword.length()) next.librePassword = librePassword;

  if (!validBaseUrl(baseUrl)) {
    webServer.send(400, "text/html; charset=utf-8", makePage("Use an HTTPS API base URL containing only a hostname, such as https://api-eu.libreview.io."));
    return;
  }
  next.libreBaseUrl = baseUrl;
  if (!parseCoordinate("weather_lat", -90.0f, 90.0f, next.weatherLatitude) ||
      !parseCoordinate("weather_lon", -180.0f, 180.0f, next.weatherLongitude) ||
      !validTimezone(weatherTimezone)) {
    webServer.send(400, "text/html; charset=utf-8", makePage("Enter valid latitude/longitude coordinates and a timezone."));
    return;
  }
  next.hasWeatherLocation = true;
  next.weatherTimezone = weatherTimezone;

  bool displaySaved = false;
  if (webServer.hasArg("reset_display")) {
    displaySaved = resetDisplaySettings();
  } else {
    DisplaySettings display = getDisplaySettings();
    if (!readDisplaySettings(display)) {
      webServer.send(400, "text/html; charset=utf-8", makePage("Check the screen and LED values and try again."));
      return;
    }
    displaySaved = setDisplaySettings(display);
  }
  if (!displaySaved) {
    webServer.send(500, "text/html; charset=utf-8", makePage("Could not save screen settings to device storage."));
    return;
  }
  if (!saveDisplayConfig(next)) {
    webServer.send(500, "text/html; charset=utf-8", makePage("Could not save network settings to device storage."));
    return;
  }

  showProvisioningSavedScreen();
  webServer.send(200, "text/html; charset=utf-8",
    "<!doctype html><meta name=\"viewport\" content=\"width=device-width\"><title>Settings saved</title><h1>Settings saved</h1><p>The display received your settings and is restarting.</p>");
  DISPLAY_LOG_INFO("provisioning", "settings_saved");
  delay(1200);
  ESP.restart();
}

static void redirectToPortal() {
  webServer.sendHeader("Location", PORTAL_URL, true);
  webServer.send(302, "text/plain", "Redirecting to device setup");
}

static String makeSetupPassword() {
  String password;
  password.reserve(8);
  for (uint8_t i = 0; i < 8; ++i) {
    password += PASSWORD_ALPHABET[esp_random() % (sizeof(PASSWORD_ALPHABET) - 1)];
  }
  return password;
}

static String makeSetupSsid() {
  const String mac = WiFi.macAddress();
  String suffix;
  for (int i = (int)mac.length() - 1; i >= 0 && suffix.length() < 4; --i) {
    char c = mac[i];
    if (c >= 'a' && c <= 'f') c = (char)(c - 'a' + 'A');
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F')) suffix = String(c) + suffix;
  }
  if (suffix.length() < 4) suffix = "0000";
  return String("DP") + suffix;
}

void startProvisioning() {
  if (portalRunning) return;
  WiFi.mode(WIFI_AP_STA);
  setupSsid = makeSetupSsid();
  setupPassword = makeSetupPassword();
  WiFi.softAPConfig(PORTAL_IP, PORTAL_IP, IPAddress(255, 255, 255, 0));
  if (!WiFi.softAP(setupSsid.c_str(), setupPassword.c_str(), 1, false, 2)) {
    DISPLAY_LOG_ERROR("provisioning", "access_point_start_failed");
    return;
  }

  dnsServer.start(53, "*", PORTAL_IP);
  if (!routesConfigured) {
    webServer.on("/", HTTP_GET, handleRoot);
    webServer.on("/save", HTTP_POST, handleSave);
    webServer.on("/generate_204", HTTP_GET, redirectToPortal);
    webServer.on("/hotspot-detect.html", HTTP_GET, redirectToPortal);
    webServer.on("/connecttest.txt", HTTP_GET, redirectToPortal);
    webServer.onNotFound(redirectToPortal);
    routesConfigured = true;
  }
  webServer.begin();
  portalRunning = true;
  setProvisioningScreen(setupSsid.c_str(), setupPassword.c_str(), true);
  DISPLAY_LOG_INFO("provisioning", "access_point_started");
}

void stopProvisioning() {
  if (!portalRunning) return;
  webServer.stop();
  dnsServer.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  portalRunning = false;
  setupSsid = "";
  setupPassword = "";
  setProvisioningScreen(nullptr, nullptr, false);
  DISPLAY_LOG_INFO("provisioning", "access_point_stopped");
}

void updateProvisioning() {
  if (!portalRunning) return;
  dnsServer.processNextRequest();
  webServer.handleClient();
}
