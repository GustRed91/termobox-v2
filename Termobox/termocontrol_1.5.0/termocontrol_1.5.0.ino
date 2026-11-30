/*
Название: Главная программа управления боксом стабилизации камеры
Версия: 1.5.0 (FreeRTOS оптимизированная)
Плата: ESP32 Dev Module
Описание: Неблокирующие задачи с корректным использованием мьютексов
*/

// ==================== БИБЛИОТЕКИ ====================
#include <OneWire.h>
#include <DallasTemperature.h>
#include <MPU9250_WE.h>
#include <Wire.h>
#include <SD.h>
#include <SPI.h>
#include <ArduinoJson.h>
#include "RTClib.h"
#include "GyverPID.h"
#include <Ethernet.h>
#include <WebServer.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"

// ==================== КОНФИГУРАЦИЯ GPIO ====================
// I2C: GPIO_NUM_21 (SDA), GPIO_NUM_22 (SCL)
// SPI: MISO=19, MOSI=23, SCK=18
#define W5500_CS    5   
#define W5500_RST   34  
#define SD_CS       15   

#define TEN_PIN         GPIO_NUM_2

#define THERMO_PIN_TEN  GPIO_NUM_14
#define THERMO_PIN_AMB  GPIO_NUM_27
#define THERMO_PIN_CAM  GPIO_NUM_26
#define THERMO_PIN_BOX  GPIO_NUM_25

#define MPU9250_ADDR 0x69

// Интервалы обновления (мс)
#define UPDATE_INTERVAL_CONTROL  1000
#define UPDATE_INTERVAL_SD       1000
#define UPDATE_INTERVAL_TEMP     1000
#define MUTEX_TIMEOUT_MS         20      // Таймаут захвата мьютекса
#define TASK_DELAY_MS            10      // Базовая задержка задач для yield CPU

// ==================== ГЛОБАЛЬНЫЕ ПЕРЕМЕННЫЕ ====================
typedef struct {
  double angle_x;
  double angle_y;
  double angle_z;
  double pitch;
  double roll;
  double temp_box_current;
  double temp_ten_current;
  double temp_cam_current;
  double temp_amb_current;
  double temp_cam_error;
  double temp_cam_target;
  double pid_output;
  double busVoltage;
} DATA_t;

DATA_t data = { 0.0 };
volatile unsigned long currentTime = 0;

String record = "";
String SerialInput = "";

// RTC и сенсоры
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

// ПИД-регулятор
float KP = 100;
float KI = 0.4;
float KD = 0;
GyverPID PID(KP, KI, KD);
const int PID_PERIOD_MS = 1000;

// Флаги управления
volatile uint8_t pusk = 1;
volatile uint8_t graph = 0;

// Ethernet
EthernetServer server(80);
byte mac[] = { 0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED };
IPAddress ip(192, 168, 0, 121);
IPAddress gateway(192, 168, 0, 1);
IPAddress subnet(255, 255, 255, 0);

// Мьютекс для защиты общих данных
SemaphoreHandle_t xMutex = NULL;

// ==================== HTML ИНТЕРФЕЙС (PROGMEM) ====================
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head>
<meta charset='utf-8'>
<title>Термобокс ESP32</title>
<meta name="viewport" content="width=device-width, initial-scale=1">
<style>
body{font-family:sans-serif;text-align:center;margin:15px;background:#f5f7fa}
h2{color:#2c3e50;margin-bottom:5px}
div{font-size:1.2em;margin:8px 0}
#t{color:#e74c3c;font-weight:bold}
.btn{display:inline-block;margin:15px 5px;padding:10px 20px;background:#3498db;color:white;
border:none;border-radius:5px;font-size:16px;cursor:pointer;text-decoration:none}
.btn:hover{background:#2980b9}
.btn-red{background:#e74c3c}
.btn-red:hover{background:#c0392b}
.status{background:white;padding:15px;border-radius:8px;box-shadow:0 2px 5px rgba(0,0,0,0.1)}
</style>
</head><body>
<h2>Термобокс — статус</h2>
<div class="status">
  <div id='c'>Уставка: --</div>
  <div id='t'>Температура: --</div>
  <div id='h'>Нагреватель: --</div>
  <div id='a'>Ошибка: --</div>
</div>
<a href='/reset_w5500' class='btn btn-red' onclick="return confirm('Перезагрузить W5500?');">🔄 W5500</a>
<a href='/reset_esp32' class='btn btn-red' onclick="return confirm('Перезагрузить ESP32?');">🔄 ESP32</a>
<script>
const u=()=>fetch('/data').then(r=>r.json()).then(d=>{
  document.getElementById('c').innerText='Уставка: '+d.c+'°C';
  document.getElementById('t').innerText='Температура: '+d.t+'°C';
  document.getElementById('h').innerText='Нагреватель: '+d.h.toFixed(1)+'°C';
  document.getElementById('a').innerText='Ошибка: '+(d.a>=0?'+':'')+d.a.toFixed(1)+'°C';
}).catch(()=>document.body.innerHTML='<h2>⚠️ Связь потеряна</h2>');
u(); setInterval(u,2000);
</script>
</body></html>
)rawliteral";

// ==================== ВСПОМОГАТЕЛЬНЫЕ ФУНКЦИИ ====================
void printAddress(uint8_t* deviceAddress) {
  for (uint8_t i = 0; i < 8; i++) {
    if (deviceAddress[i] < 16) Serial.print("0");
    Serial.print(deviceAddress[i], HEX);
  }
  Serial.println();
}

String get_time(void) {
  String str;
  DateTime now = rtc1307.now();
  if (now.hour() < 10) str += "0" + String(now.hour());
  else str += String(now.hour());
  str += ':';
  if (now.minute() < 10) str += "0" + String(now.minute());
  else str += String(now.minute());
  str += ':';
  if (now.second() < 10) str += "0" + String(now.second());
  else str += String(now.second());
  return str;
}

String get_file_name(void) {
  String str = "/";
  DateTime now = rtc1307.now();
  if (now.day() < 10) str += "0" + String(now.day());
  else str += String(now.day());
  if (now.month() < 10) str += "0" + String(now.month());
  else str += String(now.month());
  str += "20";
  str += String(now.year());
  str += "_";
  str += String(data.temp_cam_target);
  str += "_";
  str += String(KP);
  str += "_";
  str += String(KI);
  str += "_";
  str += String(KD);
  return str;
}

void printData(void) {
  Serial.print("Время: "); Serial.print(get_time());
  Serial.print(" | Uptime: "); Serial.print(currentTime/1000); Serial.print("c");
  Serial.print(" | T_amb: "); Serial.print(data.temp_amb_current);
  Serial.print(" | T_box: "); Serial.print(data.temp_box_current);
  Serial.print(" | T_cam: "); Serial.print(data.temp_cam_current);
  Serial.print(" | Err: "); Serial.print(data.temp_cam_error);
  Serial.print(" | T_ten: "); Serial.print(data.temp_ten_current);
  Serial.print(" | PID: "); Serial.println(data.pid_output);
}

void printGraghData(void) {
  Serial.print(data.temp_cam_current); Serial.print(',');
  Serial.print(data.temp_cam_target); Serial.print(',');
  Serial.println(data.temp_box_current);
}

void appendFile(fs::FS &fs, const char *path, const DATA_t *data) {
  record = "ct " + get_time() + 
           " st " + String(currentTime/1000) +
           " tamb " + String(data->temp_amb_current) +
           " tbox " + String(data->temp_box_current) +
           " tcam " + String(data->temp_cam_current) +
           " te " + String(data->temp_cam_error) +
           " thot " + String(data->temp_ten_current) +
           " PID " + String(data->pid_output) +
           " angX " + String(data->angle_x) +
           " angY " + String(data->angle_y) +
           " angZ " + String(data->angle_z) +
           " pitch " + String(data->pitch) +
           " roll " + String(data->roll) + "\r";
  
  File file = fs.open(path, FILE_APPEND);
  if (!file) {
    Serial.println("Failed to open file for appending");
    return;
  }
  file.print(record);
  file.close();
}

void write_SD(const DATA_t *data) {
  String name = get_file_name() + ".txt";
  appendFile(SD, name.c_str(), data);
}

// ==================== HTTP ОБРАБОТЧИКИ ====================
void sendProgmem(EthernetClient &client, const char *pgmStr) {
  char buffer[64];
  uint16_t i = 0;
  char c;
  while ((c = pgm_read_byte(pgmStr++)) != 0) {
    buffer[i++] = c;
    if (i == sizeof(buffer) - 1) {
      buffer[i] = '\0';
      client.print(buffer);
      i = 0;
    }
  }
  if (i > 0) {
    buffer[i] = '\0';
    client.print(buffer);
  }
}

void handleResetW5500(EthernetClient &client) {
  client.println("HTTP/1.1 200 OK");
  client.println("Content-Type: text/plain; charset=utf-8");
  client.println("Connection: close");
  client.println("Content-Length: 22");
  client.println();
  client.println("Перезагрузка W5500...");
  delay(2000);
  
  #if defined(W5500_RST)
    pinMode(W5500_RST, OUTPUT);
    digitalWrite(W5500_RST, LOW);
    delay(200);
    digitalWrite(W5500_RST, HIGH);
    delay(500);
    Serial.println("[ETH] W5500 hardware reset done");
  #endif
  
  digitalWrite(SD_CS, HIGH);
  delayMicroseconds(10);
  Ethernet.init(W5500_CS);
  Ethernet.begin(mac, ip);
  server.begin();
  Serial.print("[ETH] New IP: ");
  Serial.println(Ethernet.localIP());
}

void handleResetESP32(EthernetClient &client) {
  client.println("HTTP/1.1 200 OK");
  client.println("Content-Type: text/plain; charset=utf-8");
  client.println("Connection: close");
  client.println("Content-Length: 25");
  client.println();
  client.println("ESP32 перезагрузка...");
  delay(2000);
  ESP.restart();
}

void handleData(EthernetClient &client) {
  // Копируем данные под мьютексом
  float c = 0, t = 0, h = 0, a = 0;
  if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
    c = data.temp_cam_target;
    t = data.temp_cam_current;
    h = data.temp_ten_current;
    a = data.temp_cam_error;
    xSemaphoreGive(xMutex);
  }
  
  char json[128];
  int len = snprintf(json, sizeof(json),
                     "{\"c\":%.1f,\"t\":%.1f,\"h\":%.1f,\"a\":%.1f}",
                     c, t, h, a);

  client.println("HTTP/1.1 200 OK");
  client.println("Content-Type: application/json; charset=utf-8");
  client.println("Connection: close");
  client.print("Content-Length: ");
  client.println(len);
  client.println();
  client.print(json);
}

void handleRoot(EthernetClient &client) {
  size_t len = 0;
  while (pgm_read_byte(&INDEX_HTML[len]) != 0) len++;

  client.println("HTTP/1.1 200 OK");
  client.println("Content-Type: text/html; charset=utf-8");
  client.println("Connection: close");
  client.print("Content-Length: ");
  client.println(len);
  client.println();
  sendProgmem(client, INDEX_HTML);
}

void handleRequest(EthernetClient &client) {
  String request = client.readStringUntil('\n');
  request.trim();

  if (request.startsWith("GET /reset_w5500 ")) {
    handleResetW5500(client);
  } else if (request.startsWith("GET /reset_esp32 ")) {
    handleResetESP32(client);
  } else if (request.startsWith("GET /data ")) {
    handleData(client);
  } else if (request.startsWith("GET / ") || request.startsWith("GET /?")) {
    handleRoot(client);
  } else {
    client.println("HTTP/1.1 404 Not Found");
    client.println("Content-Type: text/plain");
    client.println("Connection: close");
    client.println();
    client.println("404 Not Found");
  }
}

// ==================== FREERTOS ЗАДАЧИ ====================

// 🔹 Задача: обновление глобального времени
void currentTimeTask(void* pvParameters) {
  while(1) {
    // Атомарное обновление currentTime
    if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
      currentTime = millis();
      xSemaphoreGive(xMutex);
    }
    vTaskDelay(pdMS_TO_TICKS(TASK_DELAY_MS));
  }
}

// 🔹 Задача: измерение температур (DS18B20)
void tempMeasure(void* pvParameters) {
  unsigned long lastUpdate = 0;
  
  while(1) {
    if (currentTime - lastUpdate >= UPDATE_INTERVAL_TEMP) {
      
      // 1. Запрос измерений (без мьютекса)
      sensor_cam.requestTemperatures();
      sensor_ten.requestTemperatures();
      sensor_box.requestTemperatures();
      sensor_amb.requestTemperatures();
      
      // 2. Ждём конвертацию (~100-200мс для 12-bit, но не блокируем надолго)
      vTaskDelay(pdMS_TO_TICKS(100));
      
      // 3. Чтение и обновление shared data (минимально под мьютексом)
      if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
        data.temp_cam_current = sensor_cam.getTempCByIndex(0);
        data.temp_ten_current = sensor_ten.getTempCByIndex(0);
        data.temp_box_current = sensor_box.getTempCByIndex(0);
        data.temp_amb_current = sensor_amb.getTempCByIndex(0);
        data.temp_cam_error = data.temp_cam_current - data.temp_cam_target;
        xSemaphoreGive(xMutex);
      }
      
      lastUpdate = currentTime;
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

// 🔹 Задача: ПИД-регулятор и управление нагревателем
void termocontrol(void* pvParameters) {
  unsigned long lastControl = 0;
  
  while(1) {
    bool doControl = false;
    float localTarget = 0, localCurrent = 0;
    uint8_t localPusk = 0;
    
    // Копируем необходимые данные
    if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
      localTarget = data.temp_cam_target;
      localCurrent = data.temp_cam_current;
      localPusk = pusk;
      if (currentTime - lastControl >= UPDATE_INTERVAL_CONTROL) {
        doControl = true;
      }
      xSemaphoreGive(xMutex);
    }
    
    if (doControl && localPusk) {
      // === ПИД-вычисления БЕЗ мьютекса ===
      PID.input = localCurrent;
      PID.setpoint = localTarget;
      PID.getResult();
      float pidResult = PID.output;
      
      // Применяем к аппаратуре
      analogWrite(TEN_PIN, (int)constrain(pidResult, 0, 255));
      
      // Обновляем pid_output в shared data
      if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
        data.pid_output = pidResult;
        xSemaphoreGive(xMutex);
        
        // Печать (можно вынести за мьютекс, но Serial медленный)
        if (graph) {
          printGraghData();
        } else {
          printData();
        }
      }
      
      lastControl = currentTime;
    }
    
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

// 🔹 Задача: запись логов на SD-карту
void sd_write(void* pvParameters) {
  unsigned long lastWrite = 0;
  DATA_t localData;  // Локальный буфер
  
  while(1) {
    // Копируем shared data в локальную переменную
    if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
      memcpy(&localData, &data, sizeof(DATA_t));
      xSemaphoreGive(xMutex);
      
      // Запись на SD (медленная операция) БЕЗ мьютекса
      if (currentTime - lastWrite >= UPDATE_INTERVAL_SD) {
        write_SD(&localData);
        lastWrite = currentTime;
      }
    }
    
    vTaskDelay(pdMS_TO_TICKS(100));  // SD медленный, не частим
  }
}

// 🔹 Задача: веб-сервер
void webTask(void* pvParameters) {
  while(1) {
    // Проверка клиента БЕЗ мьютекса
    EthernetClient client = server.available();
    
    if (client) {
      // Ожидание заголовка запроса (сеть — медленно)
      unsigned long timeout = millis() + 1000;
      while (client.available() == 0 && millis() < timeout) {
        vTaskDelay(pdMS_TO_TICKS(1));
      }

      if (client.available()) {
        handleRequest(client);
      }
      client.stop();
    }
    
    vTaskDelay(pdMS_TO_TICKS(TASK_DELAY_MS));
  }
}

// ==================== SETUP ====================
void setup() {
  Serial.begin(115200);
  Serial.println("\n=== START PROGRAM v1.5.0 ===");
  Serial.printf("Free heap at start: %u bytes\n", esp_get_free_heap_size());

  Wire.begin();
  pinMode(TEN_PIN, OUTPUT);
  digitalWrite(TEN_PIN, LOW);

  // Настройка ПИД
  data.temp_cam_target = 5.0;
  PID.setLimits(0, 255);
  PID.setpoint = data.temp_cam_target;
  PID.setDt(PID_PERIOD_MS);

  // Инициализация SPI и CS пинов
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

  // Ethernet W5500
  Serial.print("Init W5500... ");
  Ethernet.init(W5500_CS);
  Ethernet.begin(mac, ip);
  server.begin();
  Serial.println("✅ IP: " + Ethernet.localIP().toString());


  // RTC DS1307
  Serial.println("Init RTC...");
  if (!rtc1307.begin()) {
    Serial.println("❌ RTC DS1307 not found!");
  } else if (!rtc1307.isrunning()) {
    Serial.println("⚠️ RTC not running — setting time");
    rtc1307.adjust(DateTime(F(__DATE__), F(__TIME__)));
  } else {
    Serial.println("✅ RTC OK");
  }

  // Датчики DS18B20
  sensor_ten.begin();
  sensor_amb.begin();
  sensor_cam.begin();
  sensor_box.begin();

  if (!sensor_ten.getAddress(thermometer1, 0)) Serial.println("❌ Sensor 1 not found");
  if (!sensor_amb.getAddress(thermometer2, 0)) Serial.println("❌ Sensor 2 not found");
  if (!sensor_cam.getAddress(thermometer3, 0)) Serial.println("❌ Sensor 3 not found");
  if (!sensor_box.getAddress(thermometer4, 0)) Serial.println("❌ Sensor 4 not found");

  sensor_ten.setResolution(12);
  sensor_amb.setResolution(12);
  sensor_cam.setResolution(12);
  sensor_box.setResolution(12);

  Serial.print("Sensors: ");
  printAddress(thermometer1);
  printAddress(thermometer2);
  printAddress(thermometer3);
  printAddress(thermometer4);

  // Создание мьютекса
  xMutex = xSemaphoreCreateMutex();
  if (xMutex == NULL) {
    Serial.println("❌ FATAL: Mutex creation failed!");
    while(1) delay(1000);
  }
  Serial.println("✅ Mutex created");

  // Создание FreeRTOS задач (ядро 0 — коммуникации, ядро 1 — вычисления)
  // Приоритеты: tempMeasure(12) > termocontrol(11) > webTask(10) > sd_write(9) > currentTime(8)
  
  xTaskCreatePinnedToCore(currentTimeTask, "Time", 2048, NULL, 8, NULL, 0);
  vTaskDelay(10);
  
  xTaskCreatePinnedToCore(tempMeasure, "Temp", 8192, NULL, 12, NULL, 1);
  vTaskDelay(10);
  
  xTaskCreatePinnedToCore(termocontrol, "PID", 4096, NULL, 11, NULL, 1);
  vTaskDelay(10);
  
  xTaskCreatePinnedToCore(sd_write, "SD", 16384, NULL, 9, NULL, 0);
  vTaskDelay(10);
  
  xTaskCreatePinnedToCore(webTask, "Web", 8192, NULL, 10, NULL, 0);
  
  Serial.printf("✅ Tasks created. Free heap: %u bytes\n", esp_get_free_heap_size());
  delay(500);
}

// ==================== LOOP ====================
void loop() {
  // Основной цикл пустой — вся логика в FreeRTOS задачах
  // Можно добавить минимальную обработку Serial для отладки
  /*
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    if (cmd == "on") pusk = 1;
    else if (cmd == "off") pusk = 0;
    else if (cmd == "graph") graph = 1;
    else if (cmd == "monitor") graph = 0;
    else if (cmd == "heap") Serial.printf("Free heap: %u\n", esp_get_free_heap_size());
  }
  */
  vTaskDelay(pdMS_TO_TICKS(100));  // Yield CPU
}