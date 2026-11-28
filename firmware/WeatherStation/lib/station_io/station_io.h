#ifndef STATION_IO_H
#define STATION_IO_H

#include <Arduino.h>

void setupStationIo();
bool rtcIsReady();
String stationTimestamp();
uint32_t stationDateKey();
bool syncRtcFromNtp();
bool appendCsvRow(const String &row);
bool sdCardIsReady();
void testServoOnce();

#endif
