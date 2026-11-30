#include "sensors.h"
#include "types.h"
#include "rtc_time.h"

/**
 * Выводит адрес устройства OneWire в шестнадцатеричном формате.
 * @param deviceAddress Указатель на массив байтов адреса устройства.
 */
void printAddress(uint8_t* deviceAddress) {
    for (uint8_t i = 0; i < 8; i++) {
        if (deviceAddress[i] < 16) Serial.print("0");
        Serial.print(deviceAddress[i], HEX);
    }
    Serial.println();
}

/**
 * Инициализирует все датчики температуры DS18B20.
 */
void initSensors() {
    sensorsT.begin();
    sensorsT.setResolution(12);
}
