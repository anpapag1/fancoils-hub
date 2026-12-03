#include "wifi_mgr.h"
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>

static Preferences wp;
static int g_state = WS_IDLE;
static uint32_t connectStart = 0, lastRetry = 0;
static char curSsid[33] = "", newPass[65] = "";
static bool haveNewCreds = false;  // true while a user-entered network is being tried (saved only on success)
static char ipBuf[20] = "";
static void inetTask(void *);

static void beginNow(const char *ssid, const char *pass) {
  WiFi.disconnect();
  WiFi.begin(ssid, (pass && pass[0]) ? pass : NULL);
  g_state = WS_CONNECTING;
  connectStart = millis();
}

void wifi_init() {
  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);
  xTaskCreate(inetTask, "inet", 6144, NULL, 1, NULL);
  wp.begin("wifi", false);
  String s = wp.getString("ssid", "");
  if (s.length()) {
    strlcpy(curSsid, s.c_str(), sizeof curSsid);
    beginNow(curSsid, wp.getString("pass", "").c_str());
  }
}

void wifi_connect(const char *ssid, const char *pass) {
  strlcpy(curSsid, ssid, sizeof curSsid);
  strlcpy(newPass, pass ? pass : "", sizeof newPass);
  haveNewCreds = true;
  beginNow(curSsid, newPass);
}

void wifi_forget() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_STA);
  wp.remove("ssid");
  wp.remove("pass");
  curSsid[0] = 0;
  newPass[0] = 0;
  haveNewCreds = false;
  g_state = WS_IDLE;
}

void wifi_tick() {
  static uint32_t last = 0;
  if (millis() - last < 300) return;
  last = millis();
  bool up = WiFi.status() == WL_CONNECTED;
  if (g_state == WS_CONNECTING) {
    if (up) {
      g_state = WS_CONNECTED;
      if (haveNewCreds) {  // first success with a user-entered network: remember it
        wp.putString("ssid", curSsid);
        wp.putString("pass", newPass);
        haveNewCreds = false;
        newPass[0] = 0;
      }
    } else if (millis() - connectStart > 20000) {
      g_state = WS_FAILED;
      // a wrong password must not lose the working network: show the failure for ~5 s, then go back to the saved one
      lastRetry = haveNewCreds ? millis() - 25000 : millis();
      haveNewCreds = false;
      newPass[0] = 0;
      WiFi.disconnect();
    }
  } else if (g_state == WS_CONNECTED && !up) {
    g_state = WS_CONNECTING;       // dropped: auto-reconnect is running
    connectStart = millis();
  } else if (g_state == WS_FAILED && wp.isKey("ssid") && millis() - lastRetry > 30000) {
    lastRetry = millis();          // fall back to the saved network (and keep trying every 30 s if it is unreachable)
    String saved = wp.getString("ssid", "");
    strlcpy(curSsid, saved.c_str(), sizeof curSsid);
    beginNow(curSsid, wp.getString("pass", "").c_str());
  }
}

void wifi_scan_start() { WiFi.scanNetworks(true, false); }

int wifi_scan_poll(WifiNet *out, int max) {
  int n = WiFi.scanComplete();
  static uint32_t failSince = 0;
  if (n == WIFI_SCAN_RUNNING) { failSince = 0; return -1; }
  if (n < 0) {
    // "failed" also shows up for a moment right when a scan finishes: only restart if it persists
    if (!failSince) failSince = millis();
    if (millis() - failSince > 1500) { failSince = 0; WiFi.scanNetworks(true, false); }
    return -1;
  }
  failSince = 0;
  int count = 0;
  for (int i = 0; i < n && count < max; i++) {
    String s = WiFi.SSID(i);
    if (!s.length()) continue;
    bool dup = false;
    for (int k = 0; k < count; k++) if (!strcmp(out[k].ssid, s.c_str())) { dup = true; break; }
    if (dup) continue;
    strlcpy(out[count].ssid, s.c_str(), sizeof out[count].ssid);
    out[count].rssi = WiFi.RSSI(i);
    out[count].secure = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    count++;
  }
  WiFi.scanDelete();
  for (int a = 0; a < count; a++)   // strongest first
    for (int b = a + 1; b < count; b++)
      if (out[b].rssi > out[a].rssi) { WifiNet t = out[a]; out[a] = out[b]; out[b] = t; }
  return count;
}

int wifi_state() { return g_state; }
const char *wifi_ssid() { return curSsid; }
int wifi_rssi() { return WiFi.RSSI(); }
int wifi_channel() { return WiFi.channel(); }
const char *wifi_ip() {
  snprintf(ipBuf, sizeof ipBuf, "%s", WiFi.localIP().toString().c_str());
  return ipBuf;
}


static volatile int g_inet = 0;
static void inetTask(void *) {
  for (;;) {
    if (WiFi.status() != WL_CONNECTED) { g_inet = 0; vTaskDelay(pdMS_TO_TICKS(2000)); continue; }
    IPAddress ip;
    bool ok = false;
    if (WiFi.hostByName("example.com", ip)) {
      WiFiClient cl;
      ok = cl.connect(ip, 80, 3000);
      cl.stop();
    }
    g_inet = ok ? 1 : 2;
    vTaskDelay(pdMS_TO_TICKS(ok ? 45000 : 8000));   // re-check sooner while it is failing
  }
}
int wifi_internet() { return g_inet; }

void wifi_probe(char *out, int n) {
  if (WiFi.status() != WL_CONNECTED) { snprintf(out, n, "not associated"); return; }
  IPAddress dns;
  uint32_t t0 = millis();
  bool dnsOk = WiFi.hostByName("example.com", dns);
  uint32_t dnsMs = millis() - t0;
  int http = -1;
  uint32_t httpMs = 0;
  WiFiClient cl;
  cl.setTimeout(4000);
  t0 = millis();
  if (dnsOk && cl.connect(dns, 80, 4000)) {
    cl.print("GET / HTTP/1.0\r\nHost: example.com\r\nConnection: close\r\n\r\n");
    String line = cl.readStringUntil(10);   // "HTTP/1.0 200 OK"
    if (line.startsWith("HTTP/")) http = line.substring(9, 12).toInt();
    httpMs = millis() - t0;
    cl.stop();
  }
  snprintf(out, n, "ssid=%s ip=%s gw=%s dnsServer=%s | dns(example.com)=%s %ums | http=%d %ums | rssi=%d",
           WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), WiFi.gatewayIP().toString().c_str(), WiFi.dnsIP().toString().c_str(),
           dnsOk ? dns.toString().c_str() : "FAIL", (unsigned)dnsMs, http, (unsigned)httpMs, WiFi.RSSI());
}
