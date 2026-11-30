/*
 * Термобокс v2.2
 * ESP32-C6 Super Mini, Ethernet W5500, SD, DS18B20, RTC, ПИД-регулятор ТЭНа,
 * защита ТЭНа от перегрева, управление питанием камер через реле (GPIO15),
 * назначение датчиков через веб, обновление прошивки по сети (/update).
 */

#include "config.h"
#include "types.h"
#include "sensors.h"
#include "rtc_time.h"
#include "storage.h"
#include "control.h"
#include "protection.h"
#include "camera.h"
#include "web.h"
#include "cli.h"

DATA_t data = { 0.0 };
volatile unsigned long currentTime = 0;
String record = "";

RTC_DS1307 rtc1307;
OneWire oneWire(TEMP_PIN_TEN);
DallasTemperature sensorsT(&oneWire);

// ==================== НАСТРОЙКИ КОРОБОК ====================
// Адреса датчиков по умолчанию. Их можно переназначить через /sensors
// или командой sensor_set — тогда используются значения из памяти платы.
#if BOX_ID == 1
DeviceAddress sensor_ten = { 0x28, 0xEB, 0x73, 0x2, 0x0, 0x2, 0x24, 0x38 };
DeviceAddress sensor_amb = { 0x28, 0xFF, 0xB4, 0x6, 0x33, 0x17, 0x3, 0x4B };
DeviceAddress sensor_cam = { 0x28, 0x9F, 0xEB, 0x9, 0x47, 0x24, 0xB, 0x23 };
DeviceAddress sensor_box = { 0x28, 0xFF, 0x77, 0x62, 0x40, 0x17, 0x4, 0x31 };
byte mac[] = { 0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED };
IPAddress ip(192, 168, 121, 101);
#elif BOX_ID == 2
DeviceAddress sensor_ten = { 0x28, 0x48, 0xDC, 0x01, 0x47, 0x24, 0x0B, 0xAB };
DeviceAddress sensor_amb = { 0x28, 0xFF, 0xB4, 0x6, 0x33, 0x17, 0x3, 0x4B };
DeviceAddress sensor_cam = { 0x28, 0xBA, 0x4A, 0x23, 0x47, 0x24, 0x0B, 0xEB };
DeviceAddress sensor_box = { 0x28, 0xFF, 0x77, 0x62, 0x40, 0x17, 0x4, 0x31 };
// MAC отличается от коробки 1, иначе в одной сети конфликт
byte mac[] = { 0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xEE };
IPAddress ip(192, 168, 121, 112);
#else
#error "BOX_ID в config.h должен быть 1 или 2"
#endif

IPAddress gateway(192, 168, 121, 1);
IPAddress subnet(255, 255, 255, 0);
IPAddress dns(8, 8, 8, 8);

float KP = 100;
float KI = 0.4;
float KD = 0;
GyverPID PID(KP, KI, KD);

volatile uint8_t pusk = 1;
volatile uint8_t graph = 0;

EthernetServer server(WEB_SERVER_PORT);

volatile uint32_t webRequestCount = 0;
volatile uint32_t webErrorCount = 0;
volatile uint32_t sensorFaultCount = 0;

static unsigned long lastControl = 0;
static unsigned long lastUpdate = 0;
static unsigned long lastWrite = 0;
static DATA_t localData;

// ==================== НАСТРОЙКИ В ПАМЯТИ ПЛАТЫ ====================

void loadSettings() {
    Preferences p;
    p.begin("termobox", true);
    data.temp_cam_target = p.getFloat("set", 35.0);
    KP = p.getFloat("kp", 100.0);
    KI = p.getFloat("ki", 0.4);
    KD = p.getFloat("kd", 0.0);
    pusk = p.getUChar("pusk", 1);
    String s = p.getString("ip", "");
    if (s.length()) ip.fromString(s);
    s = p.getString("gw", "");
    if (s.length()) gateway.fromString(s);
    s = p.getString("mask", "");
    if (s.length()) subnet.fromString(s);
    p.end();

    if (data.temp_cam_target < TEMP_MIN || data.temp_cam_target > TEMP_MAX) data.temp_cam_target = 35.0;
    PID.Kp = KP; PID.Ki = KI; PID.Kd = KD;
    PID.setpoint = data.temp_cam_target;
    Serial.printf("[НАСТРОЙКИ] Уставка %.1f, PID %.1f/%.2f/%.1f, регулирование %s, IP %s\n",
                  data.temp_cam_target, KP, KI, KD, pusk ? "ВКЛ" : "ВЫКЛ", ip.toString().c_str());
}

void saveSettings() {
    Preferences p;
    p.begin("termobox", false);
    p.putFloat("set", data.temp_cam_target);
    p.putFloat("kp", KP);
    p.putFloat("ki", KI);
    p.putFloat("kd", KD);
    p.putUChar("pusk", pusk);
    p.putString("ip", ip.toString());
    p.putString("gw", gateway.toString());
    p.putString("mask", subnet.toString());
    p.end();
}

void saveNetwork(IPAddress newIp, IPAddress newGw, IPAddress newMask) {
    ip = newIp; gateway = newGw; subnet = newMask;
    saveSettings();
}

void applyPusk(bool on) {
    pusk = on ? 1 : 0;
    if (!pusk) {
        analogWrite(TEN_PIN, 0);
        data.pid_output = 0;
        data.pwm_output = 0;
    }
}

// ==================== SETUP / LOOP ====================

void setup() {
    Serial.begin(115200);
    unsigned long serialWait = millis();
    while (!Serial && millis() - serialWait < 3000) { delay(10); }

    Serial.println("\n=== ТЕРМОБОКС v2.2 ===");
    Serial.printf("Коробка %d, прошивка %s\n", BOX_ID, FIRMWARE_VERSION);

    // Реле и ТЭН — в безопасное состояние до всего остального
    pinMode(RELAY_PIN, OUTPUT);
    digitalWrite(RELAY_PIN, (RELAY_ACTIVE_HIGH ? LOW : HIGH));
#if RELAY2_ENABLED
    pinMode(RELAY2_PIN, OUTPUT);
    digitalWrite(RELAY2_PIN, (RELAY2_ACTIVE_HIGH ? LOW : HIGH));
#endif
    pinMode(TEN_PIN, OUTPUT);
    digitalWrite(TEN_PIN, LOW);

    loadSettings();
    PID.setLimits(0, 255);
    PID.setDt(PID_PERIOD_MS);   // период ПИД = 1000 мс (1 Гц)
    tenLoadConfig();
    camLoadConfig();
    sensorCaptureDefaults();

    Wire.begin(I2C_SDA, I2C_SCL);
    SPI.begin(SPI_SCK, SPI_MISO, SPI_MOSI, W5500_CS);

    if (!SD.begin(SD_CS, SPI, 4000000)) {
        Serial.println("Ошибка монтирования SD");
    } else {
        Serial.printf("SD: %llu МБ\n", SD.cardSize() / (1024 * 1024));
    }
    digitalWrite(SD_CS, HIGH);

    Ethernet.init(W5500_CS);
    Ethernet.begin(mac, ip, dns, gateway, subnet);
    if (Ethernet.hardwareStatus() == EthernetNoHardware) Serial.println("Ошибка: W5500 не найден");
    server.begin();
    Serial.print("Веб: http://");
    Serial.println(Ethernet.localIP());

    initRTC();
    initSensors();
    sensorLoadRoles();
    camInit();

    Serial.println("=== ГОТОВО (help — команды) ===\n");
}

void loop() {
    currentTime = millis();

    if (currentTime - lastUpdate >= UPDATE_INTERVAL_TEMP) {
        readSensors();
        tenUpdate(data.temp_ten_current, data.temp_cam_current);
        camUpdate();
        lastUpdate = currentTime;
    }

    if (currentTime - lastControl >= UPDATE_INTERVAL_CONTROL) {
        controlStep();
        lastControl = currentTime;
    }

    camTick();

    digitalWrite(W5500_CS, HIGH);
    digitalWrite(SD_CS, LOW);
    if (currentTime - lastWrite >= UPDATE_INTERVAL_SD) {
        memcpy(&localData, (const void*)&data, sizeof(DATA_t));
        write_SD(&localData);
        lastWrite = currentTime;
    }

    digitalWrite(W5500_CS, LOW);
    digitalWrite(SD_CS, HIGH);
    EthernetClient client = server.available();
    if (client) {
        handleRequest(client);
        if (client.connected()) {
            client.flush();
            client.stop();
        }
    }

    handleSerial();
}
