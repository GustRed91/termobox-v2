#ifndef SENSORS_H
#define SENSORS_H

#include "config.h"

void initSensors();

// Роли датчиков: ten (ТЭН), amb (окружающая), cam (объектив), box (корпус).
// Адреса по умолчанию берутся из config/ino, затем перекрываются сохранёнными в NVS.
void sensorCaptureDefaults();
void sensorLoadRoles();
void sensorSaveRoles();
void sensorResetRoles();

// Назначить датчик на роль по hex-адресу (16 символов). Пустой адрес — снять роль.
bool sensorSetRole(const String& role, const String& hexAddr, String& err);
bool sensorClearRole(const String& role, String& err);

// Список найденных датчиков и текущие роли одним плоским JSON.
String sensorsJson();
// Человекочитаемый отчёт в Serial.
void sensorPrintAll();

// Утилиты
String sensorAddrHex(const uint8_t* a);
bool sensorParseAddr(const String& hex, uint8_t* out);
const char* sensorRoleName(const uint8_t* a);

#endif
