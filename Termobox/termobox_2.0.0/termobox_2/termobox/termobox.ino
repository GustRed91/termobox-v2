#include "config.h"
#include "types.h"
#include "sensors.h"
#include "rtc_time.h"
#include "storage.h"
#include "control.h"
#include "web.h"
#include "cli.h"
#include "mpu9250.h"

// ==================== ОПРЕДЕЛЕНИЕ ГЛОБАЛЬНЫХ ПЕРЕМЕННЫХ ====================
DATA_t data = { 0.0 };
volatile unsigned long currentTime = 0;
String record = "";

RTC_DS1307 rtc1307;
MPU9250_WE myMPU9250 = MPU9250_WE(MPU9250_ADDR);
OneWire DS_Ten(THERMO_PIN_TEN);
OneWire DS_Amb(THERMO_PIN_AMB);
OneWire DS_Cam(THERMO_PIN_CAM);
OneWire DS_Box(THERMO_PIN_BOX);
DallasTemperature sensor_ten(&DS_Ten);
DallasTemperature sensor_amb(&DS_Amb);
DallasTemperature sensor_cam(&DS_Cam);
DallasTemperature sensor_box(&DS_Box);
uint8_t thermometer1[8], thermometer2[8], thermometer3[8], thermometer4[8];

SensorValidation_t sensor_ten_val = {0.0, 0.0, 0, false, 0};
SensorValidation_t sensor_amb_val = {0.0, 0.0, 0, false, 0};
SensorValidation_t sensor_cam_val = {0.0, 0.0, 0, false, 0};
SensorValidation_t sensor_box_val = {0.0, 0.0, 0, false, 0};

float KP = 100;
float KI = 0.4;
float KD = 0;
GyverPID PID(KP, KI, KD);

volatile uint8_t pusk = 1;
volatile uint8_t graph = 0;
bool configLoaded = false;

// 🔧 OTA Update переменные
volatile bool otaInProgress = false;
volatile uint32_t otaProgress = 0;
volatile uint32_t otaTotalSize = 0;
volatile bool otaSuccess = false;

EthernetServer server(WEB_SERVER_PORT);
byte mac[] = { 0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED };
IPAddress ip(192, 168, 10, 124);
IPAddress dns(90, 188, 84, 7);
IPAddress gateway(192, 168, 121, 39);
IPAddress subnet(255, 255, 0, 0);

SemaphoreHandle_t xMutex = NULL;

volatile uint32_t webRequestCount = 0;
volatile uint32_t webErrorCount = 0;
volatile bool webForceReset = false;

// ==================== ЗАДАЧА ВРЕМЕНИ ====================
void currentTimeTask(void* pvParameters) {
    while(1) {
        if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
            currentTime = millis();
            xSemaphoreGive(xMutex);
        }
        vTaskDelay(pdMS_TO_TICKS(TASK_DELAY_MS));
    }
}

// ==================== SETUP ====================
void setup() {
    Serial.begin(115200);
    while(!Serial) { vTaskDelay(pdMS_TO_TICKS(10)); }
    
    Serial.println("\n=== START PROGRAM v2.0.0 ===");
    Serial.printf("Free heap at start: %u bytes\n", esp_get_free_heap_size());
    
    Wire.begin();
    pinMode(TEN_PIN, OUTPUT);
    digitalWrite(TEN_PIN, LOW);
    PID.setLimits(0, 255);
    PID.setDt(PID_PERIOD_MS);
    
    pinMode(W5500_CS, OUTPUT);
    pinMode(W5500_RST, OUTPUT);
    pinMode(SD_CS, OUTPUT);
    digitalWrite(W5500_CS, HIGH);
    digitalWrite(SD_CS, HIGH);
    delay(10);
    SPI.begin();
    
    // SD-карта
    if (!SD.begin(SD_CS)) {
        Serial.println("⚠️ Failed to mount SD");
    } else {
        Serial.println("✅ SD mounted");
        uint64_t cardSize = SD.cardSize() / (1024 * 1024);
        Serial.printf("SD Size: %llu MB\n", cardSize);
    }
    digitalWrite(SD_CS, HIGH);
    delayMicroseconds(2);
    
    // Мьютекс
    Serial.println("[MUTEX] Creating mutex...");
    xMutex = xSemaphoreCreateMutex();
    if (xMutex == NULL) {
        Serial.println("❌ FATAL: Mutex creation failed!");
        while(1) { Serial.println("⚠️ System halted - no mutex"); vTaskDelay(pdMS_TO_TICKS(1000)); }
    }
    Serial.println("✅ Mutex created successfully");
    
    // Конфигурация
    initConfig();
    
    // Ethernet
    resetEthernetHardware();
    
    // RTC
    initRTC();
    
    // MPU9250
    initMPU();
    
    // Датчики
    initSensors();
    
    // Создание задач
    xTaskCreatePinnedToCore(currentTimeTask, "Time", 2048, NULL, 7, NULL, 0);
    vTaskDelay(10);
    xTaskCreatePinnedToCore(tempMeasure, "Temp", 8192, NULL, 11, NULL, 1);
    vTaskDelay(10);
    xTaskCreatePinnedToCore(termocontrol, "PID", 4096, NULL, 10, NULL, 1);
    vTaskDelay(10);
    xTaskCreatePinnedToCore(sd_write, "SD", 16384, NULL, 9, NULL, 0);
    vTaskDelay(10);
    xTaskCreatePinnedToCore(webTask, "Web", 32768, NULL, 12, NULL, 0);
    vTaskDelay(10);
    xTaskCreatePinnedToCore(serialMonitorTask, "Serial", 4096, NULL, 8, NULL, 0);
    
    Serial.printf("✅ All tasks created. Free heap: %u bytes\n", esp_get_free_heap_size());
    Serial.println("=== SYSTEM READY ===\n");
}

// ==================== LOOP ====================
void loop() {
    vTaskDelay(pdMS_TO_TICKS(1000));
}