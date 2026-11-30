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

// ==================== НАСТРОЙКИ ЭТОГО КОНТРОЛЛЕРА ====================
// Один контроллер — один бокс. IP, MAC и адреса датчиков заданы в config.h
// одним набором; второго IP в прошивке нет.
DeviceAddress sensor_ten = SENSOR_TEN_ADDR;
DeviceAddress sensor_amb = SENSOR_AMB_ADDR;
DeviceAddress sensor_cam = SENSOR_CAM_ADDR;
DeviceAddress sensor_box = SENSOR_BOX_ADDR;
byte mac[] = BOX_MAC;
IPAddress ip;
IPAddress gateway;
IPAddress subnet;
IPAddress dns(8, 8, 8, 8);

// Уникальный MAC из заводского номера ESP32: у каждой платы свой,
// иначе две платы в одной сети конфликтуют.
static void makeMac() {
    uint64_t chip = ESP.getEfuseMac();
    mac[0] = 0x02;  // локально администрируемый адрес
    for (int i = 1; i < 6; i++) mac[i] = (chip >> (8 * i)) & 0xFF;
}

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

// Неблокирующий опрос DS18B20: запускаем преобразование, читаем через 800 мс.
static bool tempConvPending = false;
static unsigned long tempConvStart = 0;

// ==================== НАСТРОЙКИ В ПАМЯТИ ПЛАТЫ ====================

void loadSettings() {
    Preferences p;
    p.begin("termobox", true);
    data.temp_cam_target = p.getFloat("set", 35.0);
    KP = p.getFloat("kp", 100.0);
    KI = p.getFloat("ki", 0.4);
    KD = p.getFloat("kd", 0.0);
    pusk = p.getUChar("pusk", 1);
    // Миграция с рабочей прошивки: там состояние регулирования лежало в ключе "on".
    if (!p.isKey("pusk") && p.isKey("on")) pusk = p.getUChar("on", 1);
    // Сетевые настройки из NVS применяем, если их меняли командой /network
    // (или они остались от рабочей прошивки). Иначе действует IP из config.h.
    if (p.getBool("net_custom", false) || p.isKey("ip")) {
        String s = p.getString("ip", "");
        if (s.length()) ip.fromString(s);
        s = p.getString("gw", "");
        if (s.length()) gateway.fromString(s);
        s = p.getString("mask", "");
        if (s.length()) subnet.fromString(s);
        Serial.println("[НАСТРОЙКИ] Используется IP, сохранённый командой /network");
    }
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
    p.end();
}

void saveNetwork(IPAddress newIp, IPAddress newGw, IPAddress newMask) {
    ip = newIp; gateway = newGw; subnet = newMask;
    Preferences p;
    p.begin("termobox", false);
    p.putString("ip", ip.toString());
    p.putString("gw", gateway.toString());
    p.putString("mask", subnet.toString());
    p.putBool("net_custom", true);
    p.end();
    Serial.printf("[СЕТЬ] Сохранён IP %s (приоритет над config.h)\n", ip.toString().c_str());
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

    // Сетевые настройки этого контроллера из config.h; сохранённые в NVS
    // (команда /network) имеют приоритет и применяются в loadSettings().
    ip.fromString(BOX_IP);
    gateway.fromString(BOX_GW);
    subnet.fromString(BOX_MASK);
#if USE_EFUSE_MAC
    makeMac();
#endif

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

    // Запуск преобразования раз в секунду; чтение — когда DS18B20 закончит,
    // не блокируя веб-сервер и реле.
    if (!tempConvPending && currentTime - lastUpdate >= UPDATE_INTERVAL_TEMP) {
        sensorsT.requestTemperatures();
        tempConvPending = true;
        tempConvStart = currentTime;
        lastUpdate = currentTime;
    }
    if (tempConvPending && currentTime - tempConvStart >= 800) {
        tempConvPending = false;
        readSensorsValues();
        tenUpdate(data.temp_ten_current, data.temp_cam_current);
        camUpdate();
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
