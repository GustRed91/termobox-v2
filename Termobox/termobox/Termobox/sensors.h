#ifndef SENSORS_H
#define SENSORS_H

#include "config.h"
#include "types.h"

void initSensors();
void printAddress(uint8_t* deviceAddress);
void tempMeasure(void* pvParameters);

#endif