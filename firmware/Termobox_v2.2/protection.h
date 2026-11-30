#ifndef PROTECTION_H
#define PROTECTION_H

#include "config.h"

// Состояние защиты ТЭНа
enum TenState {
    TEN_OK = 0,          // норма, ШИМ от ПИД без ограничений
    TEN_HALF = 1,        // T_ТЭНа выше порога warn: ШИМ снижен в 2 раза
    TEN_OFF_HOT = 2,     // T_ТЭНа выше порога off: ТЭН выключен
    TEN_OFF_SENSOR = 3,  // датчик ТЭНа в ошибке и среднее выше avg_limit: ТЭН выключен
    TEN_OFF_CAM = 4      // датчик камеры в ошибке: ТЭН выключен
};

// Настройки защиты
typedef struct {
    float warn;          // порог снижения ШИМ, °C
    float off;           // порог полного отключения, °C
    float hyst;          // запас на остывание, °C
    float avg_limit;     // порог среднего при ошибке датчика ТЭНа, °C
    uint16_t avg_count;  // количество усредняемых показаний
} TenConfig;

extern TenConfig tenCfg;

void tenLoadConfig();
void tenSaveConfig();
void tenResetConfig();
// Проверяет настройки; при ошибке возвращает false и текст причины
bool tenValidateConfig(const TenConfig &cfg, String &err);

// Обновляет состояние защиты по новым показаниям датчиков (раз в UPDATE_INTERVAL_TEMP)
void tenUpdate(float tempTen, float tempCam);
// Применяет защиту к выходу ПИД, возвращает ШИМ 0..255
int tenLimitPwm(float pidOutput);

int tenState();
float tenAverage();
uint16_t tenAverageSamples();
const char* tenStateName(int state);   // короткий код для JSON/лога
const char* tenStateText(int state);   // текст для Serial

bool isSensorError(float t);

#endif
