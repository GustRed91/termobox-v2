


// ==================== БИБЛИОТЕКИ ====================
#include <OneWire.h>
#include <DallasTemperature.h>
#include <MPU9250_WE.h>
#include <Wire.h>
#include <SD.h>
#include <SPI.h>
#include <ArduinoJson.h>
#include "RTClib.h"
#include "GyverPID.h"
#include <Ethernet.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"

#include "config.h"

void setup() {
  // put your setup code here, to run once:

}




// ==================== LOOP (ПУСТОЙ) ====================
void loop() {
  // Все задачи выполняются в FreeRTOS
  // Основной цикл пустой — просто освобождаем CPU
  vTaskDelay(pdMS_TO_TICKS(1000));
}