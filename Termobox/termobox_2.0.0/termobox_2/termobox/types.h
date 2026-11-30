#ifndef TYPES_H
#define TYPES_H

#include "config.h"

// ==================== СТРУКТУРЫ ДАННЫХ ====================
typedef struct {
    // MPU9250 - Углы
    double angle_x;
    double angle_y;
    double angle_z;
    double pitch;
    double roll;
    
    // MPU9250 - Ускорение (g)
    double acc_x;
    double acc_y;
    double acc_z;
    
    // MPU9250 - Угловая скорость (градусы/сек)
    double gyro_x;
    double gyro_y;
    double gyro_z;
    
    // Температуры
    double temp_box_current;
    double temp_ten_current;
    double temp_cam_current;
    double temp_amb_current;
    double temp_cam_error;
    double temp_cam_target;
    
    // ПИД
    double pid_output;
    
    // Напряжение
    double busVoltage;
} DATA_t;

typedef struct {
    double lastValidTemp;
    double currentTemp;
    uint16_t invalidCount;
    bool sensorError;
    uint16_t resetCount;
} SensorValidation_t;

// ==================== ГЛОБАЛЬНЫЕ ПЕРЕМЕННЫЕ (EXTERN) ====================
extern DATA_t data;
extern volatile unsigned long currentTime;
extern String record;

// RTC и сенсоры
extern RTC_DS1307 rtc1307;
extern MPU9250_WE myMPU9250;
extern OneWire DS_Ten;
extern OneWire DS_Amb;
extern OneWire DS_Cam;
extern OneWire DS_Box;
extern DallasTemperature sensor_ten;
extern DallasTemperature sensor_amb;
extern DallasTemperature sensor_cam;
extern DallasTemperature sensor_box;
extern uint8_t thermometer1[8], thermometer2[8], thermometer3[8], thermometer4[8];

extern SensorValidation_t sensor_ten_val;
extern SensorValidation_t sensor_amb_val;
extern SensorValidation_t sensor_cam_val;
extern SensorValidation_t sensor_box_val;

// ПИД-регулятор
extern float KP, KI, KD;
extern GyverPID PID;

// Флаги управления
extern volatile uint8_t pusk;
extern volatile uint8_t graph;
extern bool configLoaded;

// MPU9250
extern bool flag_mpu;

// OTA Update
extern volatile bool otaInProgress;
extern volatile uint32_t otaProgress;
extern volatile uint32_t otaTotalSize;
extern volatile bool otaSuccess;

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
void currentTimeTask(void* pvParameters);
void tempMeasure(void* pvParameters);
void termocontrol(void* pvParameters);
void sd_write(void* pvParameters);
void webTask(void* pvParameters);
void serialMonitorTask(void* pvParameters);

#endif