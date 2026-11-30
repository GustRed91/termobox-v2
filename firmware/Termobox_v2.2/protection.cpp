#include "protection.h"

/*
 * Защита ТЭНа от перегрева (корпус ТЭНа и кронштейн из PETG).
 *
 * Датчик ТЭНа исправен:
 *   T > off               -> ТЭН выключен (TEN_OFF_HOT), включается обратно при T < off - hyst
 *   T > warn              -> ШИМ / 2     (TEN_HALF),    полный ШИМ обратно при T < warn - hyst
 * Датчик ТЭНа выдаёт -127:
 *   берётся среднее последних avg_count нормальных показаний (ошибки в среднее не входят);
 *   среднее > avg_limit   -> ТЭН выключен (TEN_OFF_SENSOR) до восстановления датчика
 *   иначе ТЭН работает по ПИД; если до ошибки уже было ограничение (HALF/OFF_HOT),
 *   оно сохраняется до восстановления датчика.
 * Датчик камеры выдаёт -127:
 *   ТЭН выключен (TEN_OFF_CAM), иначе ПИД видит -127 °C и греет на 100%.
 */

TenConfig tenCfg;

static Preferences prefs;

static float tenBuf[TEN_AVG_COUNT_MAX];
static uint16_t tenBufPos = 0;    // куда писать следующее значение
static uint16_t tenBufFill = 0;   // сколько значений накоплено

static int tenCoreState = TEN_OK; // состояние по датчику ТЭНа
static int tenCurState = TEN_OK;  // итоговое состояние с учётом датчика камеры

bool isSensorError(float t) {
    // DS18B20: рабочий диапазон -55..+125 °C, -127 — обрыв/сбой.
    // Заодно отсекаем NaN и неправдоподобные значения.
    return isnan(t) || t <= -55.0 || t >= 125.0;
}

static void setDefaults(TenConfig &cfg) {
    cfg.warn = TEN_DEF_WARN;
    cfg.off = TEN_DEF_OFF;
    cfg.hyst = TEN_DEF_HYST;
    cfg.avg_limit = TEN_DEF_AVG_LIMIT;
    cfg.avg_count = TEN_DEF_AVG_COUNT;
}

bool tenValidateConfig(const TenConfig &cfg, String &err) {
    if (cfg.warn < 20 || cfg.warn > 120) { err = "warn: допустимо 20..120"; return false; }
    if (cfg.off <= cfg.warn || cfg.off > 120) { err = "off: должно быть больше warn и не больше 120"; return false; }
    if (cfg.hyst < 0.5 || cfg.hyst >= cfg.warn) { err = "hyst: допустимо 0.5..warn"; return false; }
    if (cfg.avg_limit < 0 || cfg.avg_limit >= cfg.off) { err = "avg: должно быть меньше off"; return false; }
    if (cfg.avg_count < 1 || cfg.avg_count > TEN_AVG_COUNT_MAX) {
        err = "n: допустимо 1.." + String(TEN_AVG_COUNT_MAX);
        return false;
    }
    return true;
}

void tenLoadConfig() {
    setDefaults(tenCfg);
    prefs.begin("termobox", true);
    TenConfig cfg;
    cfg.warn = prefs.getFloat("warn", tenCfg.warn);
    cfg.off = prefs.getFloat("off", tenCfg.off);
    cfg.hyst = prefs.getFloat("hyst", tenCfg.hyst);
    cfg.avg_limit = prefs.getFloat("avgl", tenCfg.avg_limit);
    cfg.avg_count = prefs.getUShort("avgn", tenCfg.avg_count);
    prefs.end();
    String err;
    if (tenValidateConfig(cfg, err)) {
        tenCfg = cfg;
    } else {
        Serial.printf("[ТЭН] Сохранённые настройки некорректны (%s), взяты значения по умолчанию\n", err.c_str());
    }
}

void tenSaveConfig() {
    prefs.begin("termobox", false);
    prefs.putFloat("warn", tenCfg.warn);
    prefs.putFloat("off", tenCfg.off);
    prefs.putFloat("hyst", tenCfg.hyst);
    prefs.putFloat("avgl", tenCfg.avg_limit);
    prefs.putUShort("avgn", tenCfg.avg_count);
    prefs.end();
}

void tenResetConfig() {
    setDefaults(tenCfg);
    tenSaveConfig();
}

float tenAverage() {
    uint16_t n = tenAverageSamples();
    if (n == 0) return 0;
    float sum = 0;
    int idx = tenBufPos;
    for (uint16_t i = 0; i < n; i++) {
        idx = (idx - 1 + TEN_AVG_COUNT_MAX) % TEN_AVG_COUNT_MAX;
        sum += tenBuf[idx];
    }
    return sum / n;
}

uint16_t tenAverageSamples() {
    return tenBufFill < tenCfg.avg_count ? tenBufFill : tenCfg.avg_count;
}

static int nextStateByTemp(int prev, float t) {
    if (t > tenCfg.off) return TEN_OFF_HOT;
    if (prev == TEN_OFF_HOT && t > tenCfg.off - tenCfg.hyst) return TEN_OFF_HOT;
    if (t > tenCfg.warn) return TEN_HALF;
    if ((prev == TEN_OFF_HOT || prev == TEN_HALF) && t > tenCfg.warn - tenCfg.hyst) return TEN_HALF;
    return TEN_OK;
}

void tenUpdate(float tempTen, float tempCam) {
    if (!isSensorError(tempTen)) {
        tenBuf[tenBufPos] = tempTen;
        tenBufPos = (tenBufPos + 1) % TEN_AVG_COUNT_MAX;
        if (tenBufFill < TEN_AVG_COUNT_MAX) tenBufFill++;
        tenCoreState = nextStateByTemp(tenCoreState, tempTen);
    } else {
        if (tenAverageSamples() > 0 && tenAverage() > tenCfg.avg_limit) {
            tenCoreState = TEN_OFF_SENSOR;
        } else if (tenCoreState == TEN_OFF_SENSOR) {
            // порог среднего подняли настройкой — снимаем отключение
            tenCoreState = TEN_OK;
        }
        // TEN_HALF / TEN_OFF_HOT, бывшие до ошибки, сохраняются до восстановления датчика
    }

    int newState = isSensorError(tempCam) ? TEN_OFF_CAM : tenCoreState;
    if (newState != tenCurState) {
        Serial.printf("[ТЭН] %s -> %s (T_ТЭНа=%.2f, среднее=%.2f по %u, T_камеры=%.2f)\n",
                      tenStateText(tenCurState), tenStateText(newState),
                      tempTen, tenAverage(), tenAverageSamples(), tempCam);
        tenCurState = newState;
    }
}

int tenLimitPwm(float pidOutput) {
    int pwm = (int)constrain(pidOutput, 0, 255);
    switch (tenCurState) {
        case TEN_OK:   return pwm;
        case TEN_HALF: return pwm / 2;
        default:       return 0;
    }
}

int tenState() {
    return tenCurState;
}

const char* tenStateName(int state) {
    switch (state) {
        case TEN_OK:         return "ok";
        case TEN_HALF:       return "half";
        case TEN_OFF_HOT:    return "off_hot";
        case TEN_OFF_SENSOR: return "off_sensor";
        case TEN_OFF_CAM:    return "off_cam";
        default:             return "unknown";
    }
}

const char* tenStateText(int state) {
    switch (state) {
        case TEN_OK:         return "норма";
        case TEN_HALF:       return "ШИМ снижен в 2 раза (перегрев)";
        case TEN_OFF_HOT:    return "ТЭН выключен (перегрев)";
        case TEN_OFF_SENSOR: return "ТЭН выключен (ошибка датчика ТЭНа, высокое среднее)";
        case TEN_OFF_CAM:    return "ТЭН выключен (ошибка датчика камеры)";
        default:             return "неизвестно";
    }
}
