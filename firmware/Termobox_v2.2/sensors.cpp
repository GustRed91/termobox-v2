#include "sensors.h"
#include "types.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

// --- Адреса по умолчанию (то, что прописано в .ino) ---
static DeviceAddress def_ten, def_amb, def_cam, def_box;

static uint8_t* rolePtr(const String& role) {
    if (role == "ten") return sensor_ten;
    if (role == "amb") return sensor_amb;
    if (role == "cam") return sensor_cam;
    if (role == "box") return sensor_box;
    return nullptr;
}

static bool roleKnown(const String& role) {
    return role == "ten" || role == "amb" || role == "cam" || role == "box";
}

String sensorAddrHex(const uint8_t* a) {
    char buf[17];
    for (int i = 0; i < 8; i++) sprintf(buf + 2 * i, "%02X", a[i]);
    return String(buf);
}

bool sensorParseAddr(const String& hex, uint8_t* out) {
    String s;
    for (unsigned int i = 0; i < hex.length(); i++) {
        char c = hex.charAt(i);
        if (isxdigit((unsigned char)c)) s += c;
    }
    if (s.length() != 16) return false;
    for (int i = 0; i < 8; i++) {
        out[i] = (uint8_t)strtoul(s.substring(2 * i, 2 * i + 2).c_str(), nullptr, 16);
    }
    return true;
}

const char* sensorRoleName(const uint8_t* a) {
    if (memcmp(a, sensor_ten, 8) == 0) return "ten";
    if (memcmp(a, sensor_amb, 8) == 0) return "amb";
    if (memcmp(a, sensor_cam, 8) == 0) return "cam";
    if (memcmp(a, sensor_box, 8) == 0) return "box";
    return "";
}

void sensorCaptureDefaults() {
    memcpy(def_ten, sensor_ten, 8);
    memcpy(def_amb, sensor_amb, 8);
    memcpy(def_cam, sensor_cam, 8);
    memcpy(def_box, sensor_box, 8);
}

void sensorLoadRoles() {
    // начинаем с адресов из .ino
    memcpy(sensor_ten, def_ten, 8);
    memcpy(sensor_amb, def_amb, 8);
    memcpy(sensor_cam, def_cam, 8);
    memcpy(sensor_box, def_box, 8);

    Preferences p;
    p.begin("termobox", true);
    uint8_t buf[8];
    if (p.getBytes("s_ten", buf, 8) == 8) memcpy(sensor_ten, buf, 8);
    if (p.getBytes("s_amb", buf, 8) == 8) memcpy(sensor_amb, buf, 8);
    if (p.getBytes("s_cam", buf, 8) == 8) memcpy(sensor_cam, buf, 8);
    if (p.getBytes("s_box", buf, 8) == 8) memcpy(sensor_box, buf, 8);
    p.end();

    Serial.printf("[ДАТЧИКИ] ten=%s amb=%s cam=%s box=%s\n",
                  sensorAddrHex(sensor_ten).c_str(), sensorAddrHex(sensor_amb).c_str(),
                  sensorAddrHex(sensor_cam).c_str(), sensorAddrHex(sensor_box).c_str());
}

void sensorSaveRoles() {
    Preferences p;
    p.begin("termobox", false);
    p.putBytes("s_ten", sensor_ten, 8);
    p.putBytes("s_amb", sensor_amb, 8);
    p.putBytes("s_cam", sensor_cam, 8);
    p.putBytes("s_box", sensor_box, 8);
    p.end();
}

void sensorResetRoles() {
    memcpy(sensor_ten, def_ten, 8);
    memcpy(sensor_amb, def_amb, 8);
    memcpy(sensor_cam, def_cam, 8);
    memcpy(sensor_box, def_box, 8);
    sensorSaveRoles();
    Serial.println("[ДАТЧИКИ] Возвращены адреса из прошивки");
}

void initSensors() {
    sensorsT.begin();
    sensorsT.setResolution(12);
    sensorsT.setWaitForConversion(false);
}

static bool sensorOnBus(const uint8_t* addr) {
    // Перечислить шину заново и проверить, что адрес реально присутствует.
    sensorsT.begin();
    sensorsT.setResolution(12);
    int n = sensorsT.getDeviceCount();
    bool found = false;
    for (int i = 0; i < n; i++) {
        DeviceAddress a;
        if (!sensorsT.getAddress(a, i)) continue;
        if (memcmp(a, addr, 8) == 0) { found = true; break; }
    }
    // После begin() режим ожидания сбрасывается — возвращаем неблокирующий опрос.
    sensorsT.setWaitForConversion(false);
    return found;
}

bool sensorSetRole(const String& role, const String& hexAddr, String& err) {
    if (!roleKnown(role)) { err = "роль: ten, amb, cam или box"; return false; }
    uint8_t* dst = rolePtr(role);
    if (hexAddr.length() == 0) return sensorClearRole(role, err);

    uint8_t addr[8];
    if (!sensorParseAddr(hexAddr, addr)) { err = "адрес: 16 hex-символов, например 28FFB4063317034B"; return false; }
    if (!sensorOnBus(addr)) { err = "датчик с таким адресом не найден на шине"; return false; }

    const char* other = sensorRoleName(addr);
    if (other[0] && role != other) {
        err = String("этот датчик уже назначен на роль ") + other;
        return false;
    }
    memcpy(dst, addr, 8);
    sensorSaveRoles();
    Serial.printf("[ДАТЧИКИ] %s = %s\n", role.c_str(), sensorAddrHex(addr).c_str());
    return true;
}

bool sensorClearRole(const String& role, String& err) {
    if (!roleKnown(role)) { err = "роль: ten, amb, cam или box"; return false; }
    uint8_t* dst = rolePtr(role);
    memset(dst, 0, 8);
    sensorSaveRoles();
    Serial.printf("[ДАТЧИКИ] роль %s снята\n", role.c_str());
    return true;
}

String sensorsJson() {
    sensorsT.begin();
    sensorsT.setResolution(12);
    int n = sensorsT.getDeviceCount();
    sensorsT.setWaitForConversion(true);
    sensorsT.requestTemperatures();
    sensorsT.setWaitForConversion(false);

    String json = "{\"count\":" + String(n);
    json += ",\"ten\":\"" + sensorAddrHex(sensor_ten) + "\"";
    json += ",\"amb\":\"" + sensorAddrHex(sensor_amb) + "\"";
    json += ",\"cam\":\"" + sensorAddrHex(sensor_cam) + "\"";
    json += ",\"box\":\"" + sensorAddrHex(sensor_box) + "\"";

    for (int i = 0; i < n && i < 16; i++) {
        DeviceAddress a;
        if (!sensorsT.getAddress(a, i)) continue;
        float t = sensorsT.getTempC(a);
        json += ",\"a" + String(i) + "\":\"" + sensorAddrHex(a) + "\"";
        json += ",\"t" + String(i) + "\":" + String(t, 2);
        json += ",\"r" + String(i) + "\":\"" + String(sensorRoleName(a)) + "\"";
    }
    json += "}";
    return json;
}

void sensorPrintAll() {
    sensorsT.begin();
    sensorsT.setResolution(12);
    int n = sensorsT.getDeviceCount();
    sensorsT.setWaitForConversion(true);
    sensorsT.requestTemperatures();
    sensorsT.setWaitForConversion(false);

    Serial.printf("\n=== ДАТЧИКИ НА ШИНЕ 1-Wire (GPIO %d) ===\n", (int)TEMP_PIN_TEN);
    Serial.printf("Найдено: %d\n", n);
    for (int i = 0; i < n; i++) {
        DeviceAddress a;
        if (!sensorsT.getAddress(a, i)) continue;
        const char* r = sensorRoleName(a);
        Serial.printf("%d) %s  %.2f C  %s\n", i + 1, sensorAddrHex(a).c_str(),
                      sensorsT.getTempC(a), r[0] ? r : "НЕ НАЗНАЧЕН");
    }
    Serial.printf("Роли: ten=%s amb=%s cam=%s box=%s\n",
                  sensorAddrHex(sensor_ten).c_str(), sensorAddrHex(sensor_amb).c_str(),
                  sensorAddrHex(sensor_cam).c_str(), sensorAddrHex(sensor_box).c_str());
    Serial.println("=========================================\n");
}
