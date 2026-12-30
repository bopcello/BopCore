#include <Arduino.h>
const int LED = 2;
void setup() { pinMode(LED, OUTPUT); }
void loop() { digitalWrite(LED, !digitalRead(LED)); delay(500); }
