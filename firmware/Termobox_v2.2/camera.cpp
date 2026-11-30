#include "camera.h"
#include "types.h"
#include "protection.h"

CamConfig camCfg;

static bool relayState = false;
static bool latched = false;
static bool manual = false;
static int camStateCur = CAM_OFF;

static unsigned long bootMs = 0;
static unsigned long stableSince = 0;
static unsigned long lastUpdateMs = 0;
static bool timeoutReported = false;

static bool rebootActive = false;
static bool rebootRestore = false;
static unsigned long rebootAt = 0;
static uint32_t rebootCount = 0;

static void setDefaults(CamConfig& c) {
    c.t_on_min = CAM_DEF_T_ON_MIN;
    c.t_off_max = CAM_DEF_T_OFF_MAX;
    c.t_off_reset = CAM_DEF_T_OFF_RESET;
    c.box_min = CAM_DEF_BOX_MIN;
    c.box_reset = CAM_DEF_BOX_RESET;
    c.band = CAM_DEF_BAND;
    c.hold_sec = CAM_DEF_HOLD_SEC;
    c.reboot_ms = CAM_DEF_REBOOT_MS;
    c.timeout_sec = CAM_DEF_TIMEOUT_SEC;
}

static int relayLevel(bool on, int activeHigh, int invert) {
    int level = on ? (activeHigh ? 1 : 0) : (activeHigh ? 0 : 1);
    if (invert) level = !level;
    return level;
}

static void relayWrite(bool on) {
    relayState = on;
    digitalWrite(RELAY_PIN, relayLevel(on, RELAY_ACTIVE_HIGH, RELAY_INVERT) ? HIGH : LOW);
#if RELAY2_ENABLED
    digitalWrite(RELAY2_PIN, relayLevel(on, RELAY2_ACTIVE_HIGH, RELAY2_INVERT) ? HIGH : LOW);
#endif
}

bool camRelay() { return relayState; }
int camState() { return camStateCur; }
bool camLatched() { return latched; }
bool camManual() { return manual; }
uint32_t camReboots() { return rebootCount; }

const char* camStateName(int s) {
    switch (s) {
        case CAM_OFF:    return "off";
        case CAM_WAIT:   return "wait";
        case CAM_ON:     return "on";
        case CAM_HOT:    return "hot";
        case CAM_COLD:   return "cold";
        case CAM_FAULT:  return "fault";
        case CAM_MANUAL: return "manual";
        default:         return "unknown";
    }
}

const char* camStateText(int s) {
    switch (s) {
        case CAM_OFF:    return "выключена (старт)";
        case CAM_WAIT:   return "ждёт стабилизации температуры";
        case CAM_ON:     return "включена";
        case CAM_HOT:    return "выключена: перегрев объектива";
        case CAM_COLD:   return "выключена: переохлаждение бокса";
        case CAM_FAULT:  return "отказ датчика, реле не меняем";
        case CAM_MANUAL: return "ручной режим";
        default:         return "неизвестно";
    }
}

void camInit() {
    pinMode(RELAY_PIN, OUTPUT);
#if RELAY2_ENABLED
    pinMode(RELAY2_PIN, OUTPUT);
#endif
    relayWrite(false);
    latched = false;
    manual = false;
    camStateCur = CAM_OFF;
    bootMs = millis();
    stableSince = 0;
    timeoutReported = false;
    rebootActive = false;
    Serial.printf("[КАМЕРА] Реле GPIO%d выключено, ждём стабилизацию\n", (int)RELAY_PIN);
#if RELAY2_ENABLED
    Serial.printf("[КАМЕРА] Второй канал реле: GPIO%d\n", (int)RELAY2_PIN);
#endif
}

void camTick() {
    if (!rebootActive) return;
    if (millis() - rebootAt < (unsigned long)camCfg.reboot_ms) return;
    relayWrite(rebootRestore);
    rebootActive = false;
    rebootCount++;
    camStateCur = manual ? CAM_MANUAL : (latched ? CAM_ON : CAM_WAIT);
    Serial.printf("[КАМЕРА] Перезагрузка завершена (всего %lu)\n", (unsigned long)rebootCount);
}

static bool sensorFaultNow() {
    return isSensorError(data.temp_cam_current) || isSensorError(data.temp_box_current);
}

static bool startConditionsMet() {
    if (!pusk) return false;
    int ts = tenState();
    if (ts == TEN_OFF_CAM || ts == TEN_OFF_SENSOR || ts == TEN_OFF_HOT) return false;
    if (data.temp_cam_current < camCfg.t_on_min) return false;
    if (fabs(data.temp_cam_current - data.temp_cam_target) > camCfg.band) return false;
    return true;
}

void camUpdate() {
    if (millis() - lastUpdateMs < 100) return;
    lastUpdateMs = millis();
    if (rebootActive) return;

    if (manual) {
        camStateCur = CAM_MANUAL;
        return;
    }

    if (sensorFaultNow()) {
        if (camStateCur != CAM_FAULT) {
            Serial.println("[КАМЕРА] Отказ датчика объектива или бокса: реле не меняем");
        }
        camStateCur = CAM_FAULT;
        stableSince = 0;
        return;
    }

    if (!latched) {
        camStateCur = CAM_WAIT;
        if (startConditionsMet()) {
            if (!stableSince) stableSince = millis();
            if (millis() - stableSince >= (unsigned long)camCfg.hold_sec * 1000UL) {
                relayWrite(true);
                latched = true;
                camStateCur = CAM_ON;
                stableSince = 0;
                Serial.printf("[КАМЕРА] Температура стабильна %.1f C: реле ВКЛ\n", data.temp_cam_current);
            }
        } else {
            stableSince = 0;
        }
        if (!timeoutReported && millis() - bootMs > camCfg.timeout_sec * 1000UL) {
            timeoutReported = true;
            Serial.printf("[КАМЕРА] Тревога: за %lu с температура не стабилизировалась\n",
                          (unsigned long)camCfg.timeout_sec);
        }
        return;
    }

    // Камера уже включалась: залипание, автоматика выключает только по авариям.
    if (data.temp_cam_current > camCfg.t_off_max) {
        if (relayState) {
            relayWrite(false);
            Serial.printf("[КАМЕРА] Перегрев объектива %.1f C: реле ВЫКЛ\n", data.temp_cam_current);
        }
        camStateCur = CAM_HOT;
        stableSince = 0;
        return;
    }
    if (data.temp_box_current < camCfg.box_min) {
        if (relayState) {
            relayWrite(false);
            Serial.printf("[КАМЕРА] Переохлаждение бокса %.1f C: реле ВЫКЛ\n", data.temp_box_current);
        }
        camStateCur = CAM_COLD;
        stableSince = 0;
        return;
    }

    if (relayState) {
        camStateCur = CAM_ON;
        return;
    }

    // Реле выключено после аварии: возвращаем только после остывания/нагрева
    // и повторного выполнения условий запуска.
    bool allow = true;
    if (camStateCur == CAM_HOT && data.temp_cam_current >= camCfg.t_off_reset) allow = false;
    if (camStateCur == CAM_COLD && data.temp_box_current <= camCfg.box_reset) allow = false;
    if (allow && startConditionsMet()) {
        if (!stableSince) stableSince = millis();
        if (millis() - stableSince >= (unsigned long)camCfg.hold_sec * 1000UL) {
            relayWrite(true);
            camStateCur = CAM_ON;
            stableSince = 0;
            Serial.println("[КАМЕРА] Температура восстановилась: реле ВКЛ");
        }
    } else {
        stableSince = 0;
    }
}

bool camManualOn(String& msg, String& warn) {
    manual = true;
    latched = true;
    relayWrite(true);
    camStateCur = CAM_MANUAL;
    warn = "";
    if (data.temp_cam_current < camCfg.t_on_min) {
        warn = String("T объектива ") + String(data.temp_cam_current, 1) + " C ниже " +
               String(camCfg.t_on_min, 1) + " C";
    } else if (data.temp_cam_current > camCfg.t_off_max) {
        warn = String("T объектива ") + String(data.temp_cam_current, 1) + " C выше " +
               String(camCfg.t_off_max, 1) + " C";
    }
    msg = "камера ВКЛ";
    Serial.printf("[КАМЕРА] Ручное включение%s\n", warn.length() ? (", " + warn).c_str() : "");
    return true;
}

bool camManualOff(String& msg) {
    manual = true;
    latched = false;
    relayWrite(false);
    camStateCur = CAM_MANUAL;
    stableSince = 0;
    msg = "камера ВЫКЛ";
    Serial.println("[КАМЕРА] Ручное выключение");
    return true;
}

void camAuto() {
    manual = false;
    if (relayState) {
        latched = true;
        camStateCur = CAM_ON;
    } else {
        latched = false;
        camStateCur = CAM_WAIT;
        stableSince = 0;
    }
    Serial.println("[КАМЕРА] Автоматический режим");
}

String camReboot() {
    if (!relayState) return "камера уже выключена";
    rebootRestore = true;
    rebootActive = true;
    rebootAt = millis();
    relayWrite(false);
    Serial.printf("[КАМЕРА] Перезагрузка: реле выключено на %u мс\n", camCfg.reboot_ms);
    return String("импульс ") + String(camCfg.reboot_ms) + " мс";
}

String camStatusJson() {
    char buf[640];
    snprintf(buf, sizeof(buf),
             "\"relay\":%d,\"cam_state\":\"%s\",\"cam_latched\":%d,\"cam_manual\":%d,"
             "\"cam_reboots\":%lu,\"cam_t\":%.2f,\"cam_box\":%.2f,"
             "\"cam_tmin\":%.1f,\"cam_tmax\":%.1f,\"cam_tmaxr\":%.1f,"
             "\"cam_boxmin\":%.1f,\"cam_boxr\":%.1f,\"cam_band\":%.1f,"
             "\"cam_hold\":%u,\"cam_reboot_ms\":%u,\"cam_timeout\":%lu",
             relayState ? 1 : 0, camStateName(camStateCur), latched ? 1 : 0, manual ? 1 : 0,
             (unsigned long)rebootCount, data.temp_cam_current, data.temp_box_current,
             camCfg.t_on_min, camCfg.t_off_max, camCfg.t_off_reset,
             camCfg.box_min, camCfg.box_reset, camCfg.band,
             camCfg.hold_sec, camCfg.reboot_ms, (unsigned long)camCfg.timeout_sec);
    return String(buf);
}

// ==================== НАСТРОЙКИ (NVS) ====================

bool camValidateConfig(const CamConfig& c, String& err) {
    if (c.t_on_min < -40 || c.t_on_min > 20) { err = "tmin: допустимо -40..20"; return false; }
    if (c.t_off_max <= c.t_on_min || c.t_off_max > 120) { err = "tmax: больше tmin и не больше 120"; return false; }
    if (c.t_off_reset >= c.t_off_max) { err = "tmaxr: меньше tmax"; return false; }
    if (c.box_min < -40 || c.box_min > 20) { err = "boxmin: допустимо -40..20"; return false; }
    if (c.box_reset <= c.box_min || c.box_reset > 40) { err = "boxr: больше boxmin"; return false; }
    if (c.band < 0.5 || c.band > 10) { err = "band: допустимо 0.5..10"; return false; }
    if (c.hold_sec < 10 || c.hold_sec > 3600) { err = "hold: допустимо 10..3600 с"; return false; }
    if (c.reboot_ms < 1000 || c.reboot_ms > 60000) { err = "reboot: допустимо 1000..60000 мс"; return false; }
    if (c.timeout_sec < 60 || c.timeout_sec > 86400) { err = "timeout: допустимо 60..86400 с"; return false; }
    return true;
}

void camLoadConfig() {
    setDefaults(camCfg);
    Preferences p;
    p.begin("termobox", true);
    CamConfig c;
    c.t_on_min = p.getFloat("c_onmin", camCfg.t_on_min);
    c.t_off_max = p.getFloat("c_offmax", camCfg.t_off_max);
    c.t_off_reset = p.getFloat("c_offrst", camCfg.t_off_reset);
    c.box_min = p.getFloat("c_boxmin", camCfg.box_min);
    c.box_reset = p.getFloat("c_boxrst", camCfg.box_reset);
    c.band = p.getFloat("c_band", camCfg.band);
    c.hold_sec = p.getUShort("c_hold", camCfg.hold_sec);
    c.reboot_ms = p.getUShort("c_rbt", camCfg.reboot_ms);
    c.timeout_sec = p.getULong("c_tmo", camCfg.timeout_sec);
    p.end();
    String err;
    if (camValidateConfig(c, err)) camCfg = c;
    else Serial.printf("[КАМЕРА] Сохранённые настройки некорректны (%s), взяты по умолчанию\n", err.c_str());
}

void camSaveConfig() {
    Preferences p;
    p.begin("termobox", false);
    p.putFloat("c_onmin", camCfg.t_on_min);
    p.putFloat("c_offmax", camCfg.t_off_max);
    p.putFloat("c_offrst", camCfg.t_off_reset);
    p.putFloat("c_boxmin", camCfg.box_min);
    p.putFloat("c_boxrst", camCfg.box_reset);
    p.putFloat("c_band", camCfg.band);
    p.putUShort("c_hold", camCfg.hold_sec);
    p.putUShort("c_rbt", camCfg.reboot_ms);
    p.putULong("c_tmo", camCfg.timeout_sec);
    p.end();
}

void camResetConfig() {
    setDefaults(camCfg);
    camSaveConfig();
}

bool camSetParam(const String& name, float value, String& err) {
    CamConfig c = camCfg;
    if (name == "tmin") c.t_on_min = value;
    else if (name == "tmax") c.t_off_max = value;
    else if (name == "tmaxr") c.t_off_reset = value;
    else if (name == "boxmin") c.box_min = value;
    else if (name == "boxr") c.box_reset = value;
    else if (name == "band") c.band = value;
    else if (name == "hold") c.hold_sec = (uint16_t)value;
    else if (name == "reboot") c.reboot_ms = (uint16_t)value;
    else if (name == "timeout") c.timeout_sec = (uint32_t)value;
    else { err = "параметр: tmin tmax tmaxr boxmin boxr band hold reboot timeout"; return false; }
    if (!camValidateConfig(c, err)) return false;
    camCfg = c;
    camSaveConfig();
    return true;
}
