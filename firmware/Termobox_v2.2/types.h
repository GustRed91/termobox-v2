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
    double temp_cam_current;   // датчик на объективе камеры
    double temp_amb_current;
    double temp_cam_error;
    double temp_cam_target;
    double pid_output;         // выход ПИД 0..255 (до ограничения защитой)
    double pwm_output;         // фактический ШИМ на ТЭН 0..255 (после защиты)
    double ten_avg;            // среднее последних нормальных показаний датчика ТЭНа
    int    ten_state;          // состояние защиты ТЭНа (TenState)
    double busVoltage;
} DATA_t;

// ==================== ГЛОБАЛЬНЫЕ ПЕРЕМЕННЫЕ ====================
extern DATA_t data;
extern volatile unsigned long currentTime;
extern String record;

// RTC и датчики
extern RTC_DS1307 rtc1307;
extern OneWire oneWire;
extern DallasTemperature sensorsT;

extern DeviceAddress sensor_ten;
extern DeviceAddress sensor_amb;
extern DeviceAddress sensor_cam;
extern DeviceAddress sensor_box;

// ПИД
extern float KP, KI, KD;
extern GyverPID PID;

// Флаги управления
extern volatile uint8_t pusk;
extern volatile uint8_t graph;

// Ethernet
extern EthernetServer server;
extern byte mac[];
extern IPAddress ip, dns, gateway, subnet;

// Статистика веба и отказов датчиков
extern volatile uint32_t webRequestCount;
extern volatile uint32_t webErrorCount;
extern volatile uint32_t sensorFaultCount;

// Настройки (NVS)
void loadSettings();
void saveSettings();
void saveNetwork(IPAddress newIp, IPAddress newGw, IPAddress newMask);
void applyPusk(bool on);

// Все параметры одним JSON (используется /status и логером)
String statusJson();

#endif
