/*
Название: Главная программа управления боксом стабилизации камеры
Версия: 1.6.0 (все задачи в FreeRTOS)
Плата: ESP32 Dev Module
Описание: Все функции в FreeRTOS задачах, loop() пустой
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
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"

// ==================== КОНФИГУРАЦИЯ GPIO ====================
#define W5500_CS    5   
#define W5500_RST   34  
#define SD_CS       15   
#define TEN_PIN     GPIO_NUM_2

#define THERMO_PIN_TEN  GPIO_NUM_14
#define THERMO_PIN_AMB  GPIO_NUM_27
#define THERMO_PIN_CAM  GPIO_NUM_26
#define THERMO_PIN_BOX  GPIO_NUM_25

#define MPU9250_ADDR 0x69

// Интервалы обновления (мс)
#define UPDATE_INTERVAL_CONTROL  1000
#define UPDATE_INTERVAL_SD       1000
#define UPDATE_INTERVAL_TEMP     1000
#define MUTEX_TIMEOUT_MS         20
#define TASK_DELAY_MS            10
#define SERIAL_CHECK_DELAY_MS    50

// Limits для уставки температуры
#define TEMP_MIN  -20.0
#define TEMP_MAX   50.0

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
.btn-green{background:#27ae60}
.btn-green:hover{background:#219a52}
.status{background:white;padding:15px;border-radius:8px;box-shadow:0 2px 5px rgba(0,0,0,0.1)}
.input-group{margin:20px 0}
.input-group label{display:block;margin-bottom:5px;font-weight:bold}
.input-group input{padding:10px;font-size:18px;width:120px;text-align:center;border:2px solid #3498db;border-radius:5px}
.input-group input:focus{outline:none;border-color:#2980b9;box-shadow:0 0 5px rgba(52,152,219,0.5)}
.msg{margin:10px;padding:10px;border-radius:5px;display:none}
.msg-success{background:#d4edda;color:#155724}
.msg-error{background:#f8d7da;color:#721c24}
</style>
</head><body>
<h2> Термобокс — статус</h2>
<div class="status">
  <div id='c'>Уставка: --°C</div>
  <div id='t'>Температура: --°C</div>
  <div id='h'>Нагреватель: --°C</div>
  <div id='a'>Ошибка: --°C</div>
</div>

<div class="input-group">
  <label for="setpoint"> Уставка температуры (°C):</label>
  <input type="number" id="setpoint" step="0.1" min="-20" max="50" value="5.0">
  <br>
  <button class="btn btn-green" onclick="setSetpoint()">💾 Сохранить</button>
</div>

<div id="msg" class="msg"></div>

<div style="margin-top:30px">
  <a href='/reset_w5500' class='btn btn-red' onclick="return confirm('Перезагрузить W5500?');">🔄 W5500</a>
  <a href='/reset_esp32' class='btn btn-red' onclick="return confirm('Перезагрузить ESP32?');">🔄 ESP32</a>
</div>

<script>
// 🔹 Флаг: пользователь редактирует поле
let isEditing = false;
const setpointInput = document.getElementById('setpoint');

// Отслеживаем фокус поля ввода
setpointInput.addEventListener('focus', () => { isEditing = true; });
setpointInput.addEventListener('blur', () => { isEditing = false; });

const u=()=>fetch('/data').then(r=>r.json()).then(d=>{
  // Обновляем текстовые отображения
  document.getElementById('c').innerText='Уставка: '+d.c.toFixed(1)+'°C';
  document.getElementById('t').innerText='Температура: '+d.t.toFixed(1)+'°C';
  document.getElementById('h').innerText='Нагреватель: '+d.h.toFixed(1)+'°C';
  document.getElementById('a').innerText='Ошибка: '+(d.a>=0?'+':'')+d.a.toFixed(1)+'°C';
  
  // 🔹 Обновляем поле ввода ТОЛЬКО если пользователь не редактирует
  if (!isEditing) {
    setpointInput.value = d.c.toFixed(1);
  }
}).catch(()=>document.body.innerHTML='<h2>⚠️ Связь потеряна</h2>');

const setSetpoint=()=>{
  const val=parseFloat(setpointInput.value);
  if(isNaN(val)||val<-20||val>50){
    showMessage('❌ Температура должна быть от -20 до 50°C','error');
    return;
  }
  fetch('/setpoint?value='+val)
    .then(r=>r.text())
    .then(d=>{
      if(d.includes('OK')){
        showMessage('✅ Уставка установлена: '+val+'°C','success');
        isEditing = false;  // Сбрасываем флаг после успешной установки
        u();  // Обновить данные
      }else{
        showMessage('❌ Ошибка установки','error');
      }
    })
    .catch(()=>showMessage('❌ Ошибка связи','error'));
};

const showMessage=(text,type)=>{
  const msg=document.getElementById('msg');
  msg.innerText=text;
  msg.className='msg msg-'+type;
  msg.style.display='block';
  setTimeout(()=>msg.style.display='none',3000);
};

u(); 
setInterval(u,2000);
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

void handleSetpoint(EthernetClient &client, String request) {
  float newValue = 0;
  bool valid = false;
  
  Serial.printf("[WEB] Full request: '%s'\n", request.c_str());
  
  // Ищем value= в строке
  int valuePos = request.indexOf("value=");
  if (valuePos >= 0) {
    String valueStr = request.substring(valuePos + 6);  // После "value="
    
    // Обрезаем до конца: пробел, &, \r, \n или конец строки
    int endPos = valueStr.indexOf(' ');
    if (endPos >= 0) valueStr = valueStr.substring(0, endPos);
    endPos = valueStr.indexOf('&');
    if (endPos >= 0) valueStr = valueStr.substring(0, endPos);
    endPos = valueStr.indexOf('\r');
    if (endPos >= 0) valueStr = valueStr.substring(0, endPos);
    endPos = valueStr.indexOf('\n');
    if (endPos >= 0) valueStr = valueStr.substring(0, endPos);
    
    newValue = valueStr.toFloat();
    Serial.printf("[WEB] Parsed value: '%s' -> %.1f\n", valueStr.c_str(), newValue);
    
    // Проверка диапазона
    if (newValue >= TEMP_MIN && newValue <= TEMP_MAX) {
      valid = true;
    } else {
      Serial.printf("[WEB] Value out of range: %.1f (min=%.1f, max=%.1f)\n", 
                   newValue, TEMP_MIN, TEMP_MAX);
    }
  } else {
    Serial.println("[WEB] ❌ 'value=' parameter not found in request");
  }
  
  // Обновляем уставку ПОД мьютексом
  if (valid && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
    data.temp_cam_target = newValue;
    PID.setpoint = newValue;
    xSemaphoreGive(xMutex);
    
    Serial.printf("[WEB] ✅ Setpoint updated: %.1f°C\n", newValue);
    
    // Формируем ответ
    String response = "OK: " + String(newValue, 1);
    client.println("HTTP/1.1 200 OK");
    client.println("Content-Type: text/plain; charset=utf-8");
    client.println("Connection: close");
    client.print("Content-Length: ");
    client.println(response.length());
    client.println();
    client.print(response);
    
  } else {
    Serial.printf("[WEB] ❌ Setpoint rejected: valid=%d, mutex=%d\n", 
                 valid, xSemaphoreTake(xMutex, pdMS_TO_TICKS(1)) == pdTRUE);
    
    String response = "ERROR: Invalid value";
    client.println("HTTP/1.1 400 Bad Request");
    client.println("Content-Type: text/plain; charset=utf-8");
    client.println("Connection: close");
    client.print("Content-Length: ");
    client.println(response.length());
    client.println();
    client.print(response);
  }
}

void handleData(EthernetClient &client) {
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

  Serial.printf("[WEB] Request: '%s'\n", request.c_str());  // Отладка

  if (request.startsWith("GET /reset_w5500")) {      // ✅ Без пробела в конце
    handleResetW5500(client);
  } 
  else if (request.startsWith("GET /reset_esp32")) { // ✅ Без пробела
    handleResetESP32(client);
  } 
  else if (request.startsWith("GET /setpoint")) {    // ✅ ИСПРАВЛЕНО: убрали пробел!
    handleSetpoint(client, request);
  } 
  else if (request.startsWith("GET /data")) {        // ✅ Без пробела
    handleData(client);
  } 
  else if (request.startsWith("GET /") || request.startsWith("GET /?")) {
    handleRoot(client);
  } 
  else {  
    Serial.println("[WEB] ❌ 404 - No match");  // Отладка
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
      
      sensor_cam.requestTemperatures();
      sensor_ten.requestTemperatures();
      sensor_box.requestTemperatures();
      sensor_amb.requestTemperatures();
      
      vTaskDelay(pdMS_TO_TICKS(100));
      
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
      PID.input = localCurrent;
      PID.setpoint = localTarget;
      PID.getResult();
      float pidResult = PID.output;
      
      analogWrite(TEN_PIN, (int)constrain(pidResult, 0, 255));
      
      if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
        data.pid_output = pidResult;
        xSemaphoreGive(xMutex);
        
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
  DATA_t localData;
  
  while(1) {
    if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
      memcpy(&localData, (const void*)&data, sizeof(DATA_t));
      xSemaphoreGive(xMutex);
      
      if (currentTime - lastWrite >= UPDATE_INTERVAL_SD) {
        write_SD(&localData);
        lastWrite = currentTime;
      }
    }
    
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

// 🔹 Задача: веб-сервер
void webTask(void* pvParameters) {
  while(1) {
    EthernetClient client = server.available();
    
    if (client) {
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

// 🔹 Задача: обработка Serial-монитора (НОВАЯ)
void serialMonitorTask(void* pvParameters) {
  String cmd = "";
  
  Serial.println("\n=== Serial Monitor Ready ===");
  Serial.println("Commands:");
  Serial.println("  on/off     - Start/stop control");
  Serial.println("  graph      - Enable graph mode");
  Serial.println("  monitor    - Disable graph mode");
  Serial.println("  set X.X    - Set temperature setpoint");
  Serial.println("  heap       - Show free heap memory");
  Serial.println("  status     - Show full status");
  Serial.println("==========================\n");
  
  while(1) {
    if (Serial.available()) {
      cmd = Serial.readStringUntil('\n');
      cmd.trim();
      
      if (cmd.length() > 0) {
        Serial.printf("[CMD] Received: %s\n", cmd.c_str());
        
        if (cmd == "on") {
          pusk = 1;
          Serial.println("✅ Control: ON");
        }
        else if (cmd == "off") {
          pusk = 0;
          Serial.println("⏸️ Control: OFF");
        }
        else if (cmd == "graph") {
          graph = 1;
          Serial.println("📊 Graph mode: ON");
        }
        else if (cmd == "monitor") {
          graph = 0;
          Serial.println("📝 Monitor mode: ON");
        }
        else if (cmd == "heap") {
          Serial.printf("💾 Free heap: %u bytes\n", esp_get_free_heap_size());
          Serial.printf("💾 Min free heap: %u bytes\n", esp_get_minimum_free_heap_size());
        }
        else if (cmd == "status") {
          if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
            Serial.println("\n=== SYSTEM STATUS ===");
            Serial.printf("Uptime: %lu sec\n", currentTime/1000);
            Serial.printf("T_ambient: %.1f°C\n", data.temp_amb_current);
            Serial.printf("T_box: %.1f°C\n", data.temp_box_current);
            Serial.printf("T_camera: %.1f°C\n", data.temp_cam_current);
            Serial.printf("T_heater: %.1f°C\n", data.temp_ten_current);
            Serial.printf("Setpoint: %.1f°C\n", data.temp_cam_target);
            Serial.printf("Error: %.1f°C\n", data.temp_cam_error);
            Serial.printf("PID output: %.1f\n", data.pid_output);
            Serial.printf("Control: %s\n", pusk ? "ON" : "OFF");
            Serial.printf("Graph mode: %s\n", graph ? "ON" : "OFF");
            Serial.println("=====================\n");
            xSemaphoreGive(xMutex);
          } else {
            Serial.println("⚠️ Cannot access shared data (mutex timeout)");
          }
        }
        else if (cmd.startsWith("set ")) {
          float val = cmd.substring(4).toFloat();
          if (val >= TEMP_MIN && val <= TEMP_MAX) {
            if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
              data.temp_cam_target = val;
              PID.setpoint = val;
              xSemaphoreGive(xMutex);
              Serial.printf("✅ Setpoint set: %.1f°C\n", val);
            } else {
              Serial.println("⚠️ Failed to update setpoint (mutex timeout)");
            }
          } else {
            Serial.printf("❌ Invalid setpoint: %.1f (range: %.1f to %.1f)\n", 
                         val, TEMP_MIN, TEMP_MAX);
          }
        }
        else if (cmd == "help") {
          Serial.println("\n=== Available Commands ===");
          Serial.println("on/off     - Start/stop control");
          Serial.println("graph      - Enable graph mode (CSV output)");
          Serial.println("monitor    - Disable graph mode");
          Serial.println("set X.X    - Set temperature setpoint (-20 to 50)");
          Serial.println("heap       - Show free heap memory");
          Serial.println("status     - Show full system status");
          Serial.println("help       - Show this help");
          Serial.println("=========================\n");
        }
        else {
          Serial.printf("⚠️ Unknown command: %s (type 'help' for list)\n", cmd.c_str());
        }
      }
      cmd = "";
    }
    
    vTaskDelay(pdMS_TO_TICKS(SERIAL_CHECK_DELAY_MS));
  }
}

// ==================== SETUP ====================
void setup() {
  Serial.begin(115200);
  while(!Serial) {
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  
  Serial.println("\n=== START PROGRAM v1.7.0 ===");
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
  delay(500);
  
  IPAddress localIP = Ethernet.localIP();
  if (localIP[0] != 0) {
    server.begin();
    Serial.println("✅ IP: " + localIP.toString());
  } else {
    Serial.println("❌ Ethernet: no IP assigned");
  }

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
    while(1) vTaskDelay(pdMS_TO_TICKS(1000));
  }
  Serial.println("✅ Mutex created");

  // Создание FreeRTOS задач
  // Приоритеты: tempMeasure(12) > termocontrol(11) > webTask(10) > serialMonitor(9) > sd_write(8) > currentTime(7)
  
  xTaskCreatePinnedToCore(currentTimeTask, "Time", 2048, NULL, 7, NULL, 0);
  vTaskDelay(10);
  
  xTaskCreatePinnedToCore(tempMeasure, "Temp", 8192, NULL, 12, NULL, 1);
  vTaskDelay(10);
  
  xTaskCreatePinnedToCore(termocontrol, "PID", 4096, NULL, 11, NULL, 1);
  vTaskDelay(10);
  
  xTaskCreatePinnedToCore(sd_write, "SD", 16384, NULL, 8, NULL, 0);
  vTaskDelay(10);
  
  xTaskCreatePinnedToCore(webTask, "Web", 8192, NULL, 10, NULL, 0);
  vTaskDelay(10);
  
  xTaskCreatePinnedToCore(serialMonitorTask, "Serial", 4096, NULL, 9, NULL, 0);
  
  Serial.printf("✅ All tasks created. Free heap: %u bytes\n", esp_get_free_heap_size());
  Serial.println("=== SYSTEM READY ===\n");
}

// ==================== LOOP (ПУСТОЙ) ====================
void loop() {
  // Все задачи выполняются в FreeRTOS
  // Основной цикл пустой — просто освобождаем CPU
  vTaskDelay(pdMS_TO_TICKS(1000));
}