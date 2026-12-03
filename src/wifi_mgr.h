// Wi-Fi station manager: scan, connect, persist credentials, auto-reconnect. No UI code in here.
#pragma once
#include <stdint.h>

enum WifiState { WS_IDLE = 0, WS_CONNECTING, WS_CONNECTED, WS_FAILED };
struct WifiNet { char ssid[33]; int rssi; bool secure; };

void wifi_init();        // load saved credentials, start the station, connect if any
void wifi_tick();        // call from loop(): connection state machine
void wifi_scan_start();  // async scan
int wifi_scan_poll(WifiNet *out, int max);  // -1 still scanning, otherwise the number of networks (strongest first)
void wifi_connect(const char *ssid, const char *pass);  // pass may be "" for an open network; saved only on success
void wifi_forget();      // disconnect and delete the saved network
int wifi_state();
const char *wifi_ssid();  // network being used / last tried
int wifi_rssi();
int wifi_channel();  // channel of the router we are on (ESP-NOW has to use the same one)
const char *wifi_ip();
void wifi_probe(char *out, int n);  // connectivity self-test: gateway, DNS, HTTP (blocking, a few seconds)
int wifi_internet();  // 0 unknown, 1 reachable, 2 associated but no internet (checked in the background)
