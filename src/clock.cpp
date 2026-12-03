#include "clock.h"
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>

struct Zone { const char *name, *offset, *tz; };
static const Zone ZONES[N_ZONES] = {
    {"Athens", "UTC+2/+3", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
    {"London", "UTC+0/+1", "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Central Europe", "UTC+1/+2", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Istanbul", "UTC+3", "<+03>-3"},
    {"Dubai", "UTC+4", "<+04>-4"},
    {"UTC", "UTC", "UTC0"},
    {"New York", "UTC-5/-4", "EST5EDT,M3.2.0,M11.1.0"},
    {"Los Angeles", "UTC-8/-7", "PST8PDT,M3.2.0,M11.1.0"},
};

static Preferences cp;
static int zone = 0;  // Athens: where this controller lives (my call, change it in Settings > Time)
static bool started = false;
static long dbgOffset = 0;  // seconds, dev only

static void applyZone() {
  if (started) {
    configTzTime(ZONES[zone].tz, "pool.ntp.org", "time.google.com");  // sets the TZ and (re)starts SNTP
  } else {
    setenv("TZ", ZONES[zone].tz, 1);
    tzset();
  }
}

void clock_init() {
  cp.begin("clock", false);
  zone = constrain((int)cp.getUChar("zone", 0), 0, N_ZONES - 1);
  applyZone();
}

void clock_tick() {
  if (!started && WiFi.status() == WL_CONNECTED) {  // SNTP keeps itself synchronised from here on
    started = true;
    applyZone();
  }
}

bool clock_valid() { return time(nullptr) > 1700000000L; }  // anything before Nov 2023 means "not set yet"

bool clock_now(struct tm *out) {
  if (!clock_valid()) return false;
  time_t t = time(nullptr) + dbgOffset;
  localtime_r(&t, out);
  return true;
}

int clock_zone() { return zone; }

void clock_set_zone(int i) {
  if (i < 0 || i >= N_ZONES) return;
  zone = i;
  cp.putUChar("zone", (uint8_t)i);
  applyZone();
}

const char *clock_zone_name(int i) { return ZONES[i].name; }
const char *clock_zone_offset(int i) { return ZONES[i].offset; }

void clock_debug_set(int h, int m) {
  dbgOffset = 0;
  struct tm t;
  if (!clock_now(&t)) return;
  long want = h * 3600L + m * 60L + 50;  // ten seconds before the minute turns
  long have = t.tm_hour * 3600L + t.tm_min * 60L + t.tm_sec;
  dbgOffset = want - have;
}
