#ifndef CAMERA_H
#define CAMERA_H

#include "config.h"

// Состояние камеры (реле питания)
enum CamState {
    CAM_OFF = 0,     // старт, реле выключено
    CAM_WAIT = 1,    // ждёт стабилизации температуры
    CAM_ON = 2,      // включена (залипла)
    CAM_HOT = 3,     // выключена из-за перегрева объектива
    CAM_COLD = 4,    // выключена из-за переохлаждения бокса
    CAM_FAULT = 5,   // отказ датчика, состояние реле не меняем
    CAM_MANUAL = 6   // ручной режим
};

struct CamConfig {
    float t_on_min;     // порог включения по объективу, °C
    float t_off_max;    // верхний предел, °C
    float t_off_reset;  // возврат после перегрева, °C
    float box_min;      // переохлаждение бокса, °C
    float box_reset;    // возврат после переохлаждения, °C
    float band;         // допуск стабилизации, °C
    uint16_t hold_sec;  // сколько держать в допуске, с
    uint16_t reboot_ms; // длительность импульса перезагрузки, мс
    uint32_t timeout_sec; // время до тревоги «не стабилизировалось», с
};

extern CamConfig camCfg;

void camInit();
void camTick();     // вызывать в каждом loop: отрабатывает импульс перезагрузки
void camUpdate();   // вызывать раз в секунду: авто-логика

bool camRelay();          // фактическое состояние реле
int  camState();          // CamState
const char* camStateName(int state);   // для JSON/лога
const char* camStateText(int state);   // для Serial
bool camLatched();
bool camManual();
uint32_t camReboots();
String camStatusJson();

// Команды. Возвращают текст ответа; warn — предупреждение для ручного включения.
bool camManualOn(String& msg, String& warn);
bool camManualOff(String& msg);
void camAuto();
String camReboot();

// Настройки (NVS)
void camLoadConfig();
void camSaveConfig();
void camResetConfig();
bool camValidateConfig(const CamConfig& cfg, String& err);
bool camSetParam(const String& name, float value, String& err);

#endif
