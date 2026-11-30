#ifndef CONFIG_H
#define CONFIG_H

// ==================== БИБЛИОТЕКИ ====================
#include <OneWire.h>
#include <DallasTemperature.h>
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
#include "esp_system.h"

// Конфигурация GPIO
#define I2C_SDA 18
#define I2C_SCL 19

// Настройка SPI пинов
#define SPI_SCK  GPIO_NUM_6
#define SPI_MOSI GPIO_NUM_2
#define SPI_MISO GPIO_NUM_7

#define LED_PIN  15 

#define W5500_CS        GPIO_NUM_3
#define W5500_RST       GPIO_NUM_1
#define SD_CS           GPIO_NUM_15

#define TEMP_PIN_TEN    GPIO_NUM_0

#define TEN_PIN         GPIO_NUM_20

// Интервалы обновления (мс)
#define UPDATE_INTERVAL_CONTROL  1000
#define UPDATE_INTERVAL_SD       5000
#define UPDATE_INTERVAL_TEMP     2000
#define MUTEX_TIMEOUT_MS         20
#define TASK_DELAY_MS            10
#define SERIAL_CHECK_DELAY_MS    100
#define WEB_TIMEOUT_MS           1000

// Границы для уставки температуры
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

#endif