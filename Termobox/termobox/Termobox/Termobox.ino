#include "config.h"
#include "types.h"
#include "sensors.h"
#include "rtc_time.h"
#include "storage.h"
#include "control.h"
#include "web.h"
#include "cli.h"

DATA_t data = { 0.0 };
volatile unsigned long currentTime = 0;
String record = "";

RTC_DS1307 rtc1307;

OneWire oneWire(TEMP_PIN_TEN);

DallasTemperature sensorsT(&oneWire);

DeviceAddress sensor_ten = { 0x28, 0xEB, 0x73, 0x2, 0x0, 0x2, 0x24, 0x38 };
DeviceAddress sensor_amb = { 0x28, 0xFF, 0xB4, 0x6, 0x33, 0x17, 0x3, 0x4B };
DeviceAddress sensor_cam = { 0x28, 0x9F, 0xEB, 0x9, 0x47, 0x24, 0xB, 0x23 };
DeviceAddress sensor_box = { 0x28, 0xFF, 0x77, 0x62, 0x40, 0x17, 0x4, 0x31 };

float KP = 100;
float KI = 0.4;
float KD = 0;
GyverPID PID(KP, KI, KD);

volatile uint8_t pusk = 1;
volatile uint8_t graph = 0;

byte mac[] = {0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED};
IPAddress ip(192, 168, 146, 101);
IPAddress gateway(192, 168, 121, 39);
IPAddress subnet(255, 255, 255, 0);
IPAddress dns(192, 168, 121, 1);

EthernetServer server(80);

String cmd = "";

volatile uint32_t webRequestCount = 0;
volatile uint32_t webErrorCount = 0;
volatile bool webForceReset = false;

unsigned long lastControl = 0;
unsigned long lastUpdate = 0;

unsigned long lastHealthCheck = 0;

unsigned long lastWrite = 0;
DATA_t localData;

void setup() {
    Serial.begin(115200);
    while(!Serial) { vTaskDelay(pdMS_TO_TICKS(10)); }
    
    Serial.println("\n=== ИНИЦИАЛИЗАЦИЯ ПРОГРАММЫ ===");
    
    Wire.begin(I2C_SDA, I2C_SCL);

    pinMode(TEN_PIN, OUTPUT);   

    digitalWrite(TEN_PIN, LOW);
    PID.setLimits(0, 255);
    PID.setDt(PID_PERIOD_MS);
    data.temp_cam_target = 35;
    PID.setpoint = data.temp_cam_target;


    delay(10);
    SPI.begin(SPI_SCK, SPI_MISO, SPI_MOSI, W5500_CS);

    digitalWrite(W5500_CS, HIGH);
    // SD-карта
    if (!SD.begin(SD_CS, SPI, 4000000)) {
        Serial.println("Ошибка монтирования карты SD");
    } else {
        Serial.println("✅ SD-карта смонтирована");
        uint64_t cardSize = SD.cardSize() / (1024 * 1024);
        Serial.printf("Размер SD: %llu МБ\n", cardSize);
    }
    delayMicroseconds(2);
    
    digitalWrite(SD_CS, HIGH);
    // Ethernet
    Ethernet.init(W5500_CS);
    Ethernet.begin(mac, ip, dns, gateway, subnet);
    if (Ethernet.hardwareStatus() == EthernetNoHardware) {
        Serial.println("Ошибка: W5500 не найден!");
    }
    server.begin();
    Serial.print("Сервер запущен на: http://");
    Serial.println(Ethernet.localIP());
    digitalWrite(W5500_CS, HIGH);
    // RTC
    initRTC();
  
    // Датчики
    initSensors();

    Serial.println("=== СИСТЕМА ГОТОВА ===\n");
}

void loop() {

  currentTime = millis();

  if (currentTime - lastUpdate >= UPDATE_INTERVAL_TEMP) {
    sensorsT.requestTemperatures();
    delay(100);

    data.temp_cam_current = sensorsT.getTempC(sensor_cam);
    data.temp_ten_current = sensorsT.getTempC(sensor_ten);
    data.temp_box_current = sensorsT.getTempC(sensor_box);
    data.temp_amb_current = sensorsT.getTempC(sensor_amb);
    data.temp_cam_error = data.temp_cam_current - data.temp_cam_target;
  }

  if (pusk && (currentTime - lastControl) >= UPDATE_INTERVAL_CONTROL) {
      PID.input = data.temp_cam_current;
      PID.setpoint = data.temp_cam_target;
      PID.getResult();
      float pidResult = PID.output;
      analogWrite(TEN_PIN, (int)constrain(pidResult, 0, 255));
      data.pid_output = pidResult;
      if (graph) {
          printGraghData();
      } else {
          printData();
      }
      lastControl = currentTime;
  }
  if (!pusk)  {
    analogWrite(TEN_PIN, 0);
    Serial.println("Система выключена!");
  }
   digitalWrite(W5500_CS, HIGH);
   digitalWrite(SD_CS, LOW);
  // Если пришло время записи
  if (currentTime - lastWrite >= UPDATE_INTERVAL_SD) {
    memcpy(&localData, (const void*)&data, sizeof(DATA_t));
    write_SD(&localData);
    lastWrite = currentTime;
  }

   digitalWrite(W5500_CS, LOW);
   digitalWrite(SD_CS, HIGH);
  EthernetClient client = server.available();
  if (client) {
    bool clientHandled = false;
    try {
        handleRequest(client);
        clientHandled = true;
    } catch (...) {
        Serial.println("[WEB] Исключение в handleRequest");
        webErrorCount++;
    }
    if (client.connected()) {
        client.flush();
        client.stop();
    }
    if (!clientHandled) {
        client.stop();
    }
  }

    if (Serial.available()) {
        cmd = Serial.readStringUntil('\n');
        cmd.trim();
        if (cmd.length() > 0) {
            Serial.printf("[COMMAND] Получена: %s\n", cmd.c_str());
            if (cmd == "on") {
                pusk = 1;
                Serial.println("Управление: ВКЛ (сохранено)");
            }
            else if (cmd == "off") {
                pusk = 0;
                Serial.println("Управление: ВЫКЛ (сохранено)");
            }
            else if (cmd == "graph") {
                graph = 1;
                Serial.println("Режим графика: ВКЛ (сохранено)");
            }
            else if (cmd == "monitor") {
                graph = 0;
                Serial.println("Режим монитора: ВКЛ (сохранено)");
            }
            else if (cmd == "list_files") {
                Serial.println("\n=== ФАЙЛЫ НА SD ===");
                File root = SD.open("/");
                if (root) {
                    File file = root.openNextFile();
                    while (file) {
                        if (!file.isDirectory()) {
                            Serial.printf(" %s (%u байт)\n", file.name(), file.size());
                        }
                        file = root.openNextFile();
                    }
                    root.close();
                }
                Serial.println("===================\n");
            }
            else if (cmd == "status") {
            Serial.println("\n=== СТАТУС СИСТЕМЫ ===");
            Serial.printf("Время работы: %lu сек\n", currentTime/1000);
            Serial.printf("T_окружения: %.1f°C\n", data.temp_amb_current);
            Serial.printf("T_корпуса: %.1f°C\n", data.temp_box_current);
            Serial.printf("T_камеры: %.1f°C\n", data.temp_cam_current);
            Serial.printf("T_нагревателя: %.1f°C\n", data.temp_ten_current);
            Serial.printf("Уставка: %.1f°C\n", data.temp_cam_target);
            Serial.printf("Ошибка: %.1f°C\n", data.temp_cam_error);
            Serial.printf("Выход ПИД: %.1f\n", data.pid_output);
            Serial.printf("Коэффициенты ПИД: KP=%.1f, KI=%.2f, KD=%.1f\n", KP, KI, KD);
            Serial.printf("Управление: %s\n", pusk ? "ВКЛ" : "ВЫКЛ");
            Serial.printf("Режим графика: %s\n", graph ? "ВКЛ" : "ВЫКЛ");
            Serial.printf("IP Ethernet: %s\n", Ethernet.localIP().toString().c_str());
            Serial.println("=====================\n");
            }
            else if (cmd.startsWith("pid ")) {
                String args = cmd.substring(4);
                float k1 = args.toFloat();
                int p1 = args.indexOf(' ');
                if (p1 >= 0) {
                    String rest = args.substring(p1 + 1);
                    float k2 = rest.toFloat();
                    int p2 = rest.indexOf(' ');
                    if (p2 >= 0) {
                    float k3 = rest.substring(p2 + 1).toFloat();
                        KP = k1; KI = k2; KD = k3;
                        PID.Kp = KP;
                        PID.Ki = KI;
                        PID.Kd = KD;
                        Serial.printf("ПИД установлен: KP=%.1f, KI=%.2f, KD=%.1f (сохранено)\n", KP, KI, KD);
                    }
                }
            }
            else if (cmd.startsWith("set ")) {
                float val = cmd.substring(4).toFloat();
                if (val >= TEMP_MIN && val <= TEMP_MAX) {
                    data.temp_cam_target = val;
                    PID.setpoint = val;
                    Serial.printf("Уставка установлена: %.1f°C (сохранено)\n", val);
                } else {
                    Serial.printf("Недопустимая уставка: %.1f (диапазон: %.1f до %.1f)\n", val, TEMP_MIN, TEMP_MAX);
                }
            }
            else if (cmd == "help") {
                Serial.println("\n=== Доступные команды ===");
                Serial.println("on/off       - Запуск/остановка управления");
                Serial.println("graph        - Включить режим графика (вывод CSV)");
                Serial.println("monitor      - Выключить режим графика");
                Serial.println("set X.X      - Установить уставку температуры (-20 до 50)");
                Serial.println("pid K K K    - Установить коэффициенты ПИД (KP KI KD)");
                Serial.println("heap         - Показать свободную память");
                Serial.println("status       - Показать полный статус системы");
                Serial.println("web_reset    - Перезапустить Ethernet интерфейс");
                Serial.println("save_config  - Принудительно сохранить конфигурацию на SD");
                Serial.println("reset_config - Сбросить конфигурацию к умолчанию");
                Serial.println("list_files   - Список всех файлов на SD-карте");
                Serial.println("sensors      - Показать статус валидации датчиков");
                Serial.println("reset_sensors- Сбросить все датчики температуры");
                Serial.println("help         - Показать эту справку");
                Serial.println("=========================\n");
            }
            else {
                Serial.printf("Неизвестная команда: %s (введите 'help' для списка)\n", cmd.c_str());
            }
        }
        cmd = "";
    }
}