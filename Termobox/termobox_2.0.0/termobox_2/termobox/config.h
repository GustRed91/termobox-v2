#ifndef CONFIG_H
#define CONFIG_H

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
#include <Update.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "esp_system.h"

// ==================== КОНФИГУРАЦИЯ GPIO ====================
#define W5500_CS    5
#define W5500_RST   34
#define SD_CS       15
#define TEN_PIN     GPIO_NUM_2
#define THERMO_PIN_TEN  GPIO_NUM_14
#define THERMO_PIN_AMB  GPIO_NUM_27
#define THERMO_PIN_CAM  GPIO_NUM_26
#define THERMO_PIN_BOX  GPIO_NUM_25
#define MPU9250_ADDR 0x69

// Интервалы обновления (мс)
#define UPDATE_INTERVAL_CONTROL  1000
#define UPDATE_INTERVAL_SD       1000
#define UPDATE_INTERVAL_TEMP     2000
#define MUTEX_TIMEOUT_MS         20
#define TASK_DELAY_MS            10
#define SERIAL_CHECK_DELAY_MS    50
#define WEB_TIMEOUT_MS           100

// Limits для уставки температуры
#define TEMP_MIN  -20.0
#define TEMP_MAX   50.0

// Валидация сенсоров
#define TEMP_JUMP_THRESHOLD 5.0    
#define MAX_INVALID_COUNT 50       
#define SENSOR_RESET_DELAY 1000    

// ПИД
#define PID_PERIOD_MS 1000

// Ethernet
#define WEB_SERVER_PORT 80

// OTA Update
#define OTA_MAX_SIZE (1024 * 1024 * 2)  // 2MB max

#endif