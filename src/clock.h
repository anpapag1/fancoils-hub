// Wall-clock time: NTP over Wi-Fi plus a saved time zone. Everything else (schedules, the clock on Home) asks this module.
#pragma once
#include <stdint.h>
#include <time.h>

#define N_ZONES 8

void clock_init();                    // load the saved zone (call once at boot)
void clock_tick();                    // call from loop(): starts NTP once the network is up
bool clock_valid();                   // true once the time has been set by NTP
bool clock_now(struct tm *out);       // local time, false while not valid
int clock_zone();
void clock_set_zone(int i);           // saved, applied immediately
const char *clock_zone_name(int i);   // "Athens"
const char *clock_zone_offset(int i); // "UTC+2/+3"
void clock_debug_set(int h, int m);   // dev: pretend it is h:m (today) - lets schedules be tested
