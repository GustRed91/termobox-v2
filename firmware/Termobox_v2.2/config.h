#ifndef CONFIG_H
#define CONFIG_H

// ==================== ЭТОТ КОНТРОЛЛЕР ====================
// Один контроллер обслуживает один бокс: в прошивке один IP, один MAC
// и один набор адресов датчиков. Для второго бокса поменяйте значения
// в этом блоке (BOX_ID, BOX_IP, BOX_MAC и адреса датчиков).
// Адреса датчиков можно потом переназначить через веб (/sensors)
// или командой sensor_set — тогда используются значения из памяти платы.
#define BOX_ID   1
#define BOX_IP   "192.168.121.101"
#define BOX_GW   "192.168.121.1"
#define BOX_MASK "255.255.255.0"
#define BOX_MAC  { 0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED }
// 1 — MAC из заводского номера ESP32 (у каждой платы свой, как в рабочей прошивке);
// 0 — использовать BOX_MAC из строки выше.
#define USE_EFUSE_MAC 1

#define SENSOR_TEN_ADDR { 0x28, 0xEB, 0x73, 0x2, 0x0, 0x2, 0x24, 0x38 }
#define SENSOR_AMB_ADDR { 0x28, 0xFF, 0xB4, 0x6, 0x33, 0x17, 0x3, 0x4B }
#define SENSOR_CAM_ADDR { 0x28, 0x9F, 0xEB, 0x9, 0x47, 0x24, 0xB, 0x23 }
#define SENSOR_BOX_ADDR { 0x28, 0xFF, 0x77, 0x62, 0x40, 0x17, 0x4, 0x31 }

#define FIRMWARE_VERSION "2.2"

// ==================== БИБЛИОТЕКИ ====================
#include <Arduino.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <Wire.h>
#include <SD.h>
#include <SPI.h>
#include "RTClib.h"
#include "GyverPID.h"
#include <Ethernet.h>
#include <Preferences.h>
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// ==================== GPIO (плата ESP32-C6 Super Mini) ====================
// Сверено со схемой ПИД-регулятора: W5500 и SD на одной шине SPI.
#define I2C_SDA 18
#define I2C_SCL 19

#define SPI_SCK  GPIO_NUM_6
#define SPI_MOSI GPIO_NUM_7
#define SPI_MISO GPIO_NUM_2

#define W5500_CS        GPIO_NUM_3
#define W5500_RST       GPIO_NUM_1
#define SD_CS           GPIO_NUM_4

// Датчики DS18B20 (1-Wire)
#define TEMP_PIN_TEN    GPIO_NUM_0

// Нагреватель: ШИМ через MOSFET HW-532
#define TEN_PIN         GPIO_NUM_20

// Реле питания камер: два канала, оба NO, управление низким уровнем (0 В = включено).
#define RELAY_PIN        GPIO_NUM_15
#define RELAY_ACTIVE_HIGH 0   // 0 — реле включается низким уровнем (землёй)
#define RELAY_INVERT      0   // 1 — инвертировать выход (резерв)

// Второй канал реле управляется другой платой, поэтому наш выход не задействован.
// Оставляем 0, чтобы не конфликтовать с чужим управляющим сигналом.
#define RELAY2_ENABLED    0
#define RELAY2_PIN        GPIO_NUM_14
#define RELAY2_ACTIVE_HIGH 0
#define RELAY2_INVERT      0

// ==================== ИНТЕРВАЛЫ ====================
#define UPDATE_INTERVAL_CONTROL  1000
#define UPDATE_INTERVAL_SD       5000
#define UPDATE_INTERVAL_TEMP     1000   // датчики и логика камеры — 1 раз в секунду (1 Гц)
#define WEB_TIMEOUT_MS           1000

// ==================== УСТАВКА ====================
#define TEMP_MIN  -20.0
#define TEMP_MAX   50.0

// ==================== ПИД ====================
#define PID_PERIOD_MS 1000

// ==================== Ethernet ====================
#define WEB_SERVER_PORT 80

// ==================== ЗАЩИТА ТЭНА (значения по умолчанию) ====================
#define TEN_DEF_WARN       65.0
#define TEN_DEF_OFF        70.0
#define TEN_DEF_HYST        5.0
#define TEN_DEF_AVG_LIMIT  55.0
#define TEN_DEF_AVG_COUNT  100
#define TEN_AVG_COUNT_MAX  300

// DallasTemperature возвращает -127 при ошибке датчика
#define SENSOR_ERROR_TEMP  -127.0

// ==================== КАМЕРА (значения по умолчанию) ====================
// Порог включения: не ниже -5 °C по датчику на объективе.
#define CAM_DEF_T_ON_MIN     (-5.0)
// Верхний предел: выше +45 °C камера выключается.
#define CAM_DEF_T_OFF_MAX     45.0
// Возврат после перегрева: ниже +40 °C можно снова включать.
#define CAM_DEF_T_OFF_RESET   40.0
// Переохлаждение: ниже -5 °C по датчику бокса камера выключается.
#define CAM_DEF_BOX_MIN      (-5.0)
// Возврат после переохлаждения: бокс выше -4 °C.
#define CAM_DEF_BOX_RESET    (-4.0)
// Стабилизация: уставка ±2 °C, держится 60 с.
#define CAM_DEF_BAND          2.0
#define CAM_DEF_HOLD_SEC      60
// Импульс перезагрузки камеры, мс
#define CAM_DEF_REBOOT_MS     10000
// Сколько ждать стабилизации до тревоги, с
#define CAM_DEF_TIMEOUT_SEC   3600

// ==================== ОБНОВЛЕНИЕ ПРОШИВКИ ПО СЕТИ (/update) ====================
#define OTA_PASSWORD_DEFAULT "termobox"
#define OTA_DATA_TIMEOUT_MS  15000

#endif
