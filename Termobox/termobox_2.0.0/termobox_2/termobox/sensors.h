#ifndef SENSORS_H
#define SENSORS_H

#include "config.h"
#include "types.h"

void initSensors();
void resetTemperatureSensor(OneWire* ds, DallasTemperature* sensor, const char* sensorName);
bool validateTemperature(SensorValidation_t* sensorVal, double newTemp, const char* sensorName);
void printAddress(uint8_t* deviceAddress);
void tempMeasure(void* pvParameters);

#endif