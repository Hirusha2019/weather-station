#ifndef FIREBASE_SYNC_H
#define FIREBASE_SYNC_H

#include <Arduino.h>

void firebaseSyncBegin();
void firebaseSyncPublish(const String &publicJson, const String &developerJson);
bool firebaseSyncTakeServoTest();
void firebaseSyncCompleteServoTest();

#endif
