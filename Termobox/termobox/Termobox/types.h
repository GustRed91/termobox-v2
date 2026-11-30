#ifndef TYPES_H
#define TYPES_H

#include "config.h"

// ==================== СТРУКТУРЫ ДАННЫХ ====================
typedef struct {
    double angle_x;
    double angle_y;
    double angle_z;
    double pitch;
    double roll;
    double temp_box_current;
    double temp_ten_current;
    double temp_cam_current;
    double temp_amb_current;
    double temp_cam_error;
    double temp_cam_target;
    double pid_output;
    double busVoltage;
} DATA_t;


// ==================== ГЛОБАЛЬНЫЕ ПЕРЕМЕННЫЕ (EXTERN) ====================
extern DATA_t data;
extern volatile unsigned long currentTime;
extern String record;

// RTC и сенсоры
extern RTC_DS1307 rtc1307;

extern OneWire oneWire;

extern DallasTemperature sensorsT;

extern DeviceAddress sensor_ten;
extern DeviceAddress sensor_amb;
extern DeviceAddress sensor_cam;
extern DeviceAddress sensor_box;

extern uint8_t thermometer1[8], thermometer2[8], thermometer3[8], thermometer4[8];


// ПИД-регулятор
extern float KP, KI, KD;
extern GyverPID PID;

// Флаги управления
extern volatile uint8_t pusk;
extern volatile uint8_t graph;
extern bool configLoaded;

// Ethernet
extern EthernetServer server;
extern byte mac[];
extern IPAddress ip, dns, gateway, subnet;

// Мьютекс
extern SemaphoreHandle_t xMutex;

// Статистика Веба
extern volatile uint32_t webRequestCount;
extern volatile uint32_t webErrorCount;
extern volatile bool webForceReset;

// ==================== ОБЪЯВЛЕНИЯ ФУНКЦИЙ ЗАДАЧ ====================
void control(void* pvParameters);
void logging(void* pvParameters);
void serialMonitorTask(void* pvParameters);

#endif