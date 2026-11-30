/*
Название: Главная программа управления боксом стабилизации камеры
Версия: 1.4.0
Плата: ESP32 Dev Module
*/


// Библиотеки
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
#include <SPI.h>
#include <WebServer.h>


// Конфиг-определения
//MPU9250
//I2C
//GPIO_NUM_21   //I2C SDA
//GPIO_NUM_22   //I2C SCL
//SD card
//MISO                    19
//MOSI                    23
//SCK                     18
#define W5500_CS    5   
#define W5500_RST   34  
#define SD_CS       15   

#define TEN_PIN         GPIO_NUM_2         //ten

#define THERMO_PIN_TEN  GPIO_NUM_14  //in dallas temp
#define THERMO_PIN_AMB  GPIO_NUM_27  //in dallas temp
#define THERMO_PIN_CAM  GPIO_NUM_26
#define THERMO_PIN_BOX  GPIO_NUM_25

#define MPU9250_ADDR 0x69


#define updateIntervalControl  1000
#define updateIntervalSD  1000
#define updateIntervalTemp  1000


typedef struct DATA {
  double angle_x;
  double angle_y;
  double angle_z;
  double pitch;
  double roll;
  double temp_box_current;  //box
  double temp_ten_current;  //box
  double temp_cam_current;  //box
  double temp_amb_current;  //box
  double temp_cam_error;                       //max temper
  double temp_cam_target;
  double pid_output;
  double busVoltage;
};
DATA data = { 0.0 };

String record = "";                     //строка текущей записи


// Создаем экземпляр объекта RTC DS1307
RTC_DS1307 rtc1307;

// Создаем экземпляр объекта MPU9250
MPU9250_WE myMPU9250 = MPU9250_WE(MPU9250_ADDR);


// Создаем экземпляры объектов OneWire для общения с датчиками
OneWire DS_Ten(THERMO_PIN_TEN);
OneWire DS_Amb(THERMO_PIN_AMB);
OneWire DS_Cam(THERMO_PIN_CAM);
OneWire DS_Box(THERMO_PIN_BOX);

DallasTemperature sensor_ten(&DS_Ten);
DallasTemperature sensor_amb(&DS_Amb);
DallasTemperature sensor_cam(&DS_Cam);
DallasTemperature sensor_box(&DS_Box);

uint8_t thermometer1[8], thermometer2[8], thermometer3[8], thermometer4[8];


int fun_speed = 0;

float KP = 100;
float KI = 0.4;
float KD = 0;

GyverPID PID(KP, KI, KD);  //запускаем функцию пид регулятора
int period = 1000;          // период подстройки ПИД-регулятора


const unsigned long updateInterval = 1000;
static unsigned long updateTimer = 0, currentTime = 0,resetTimer = 0;


uint8_t pusk = 1, graph = 0;
String SerialInput = "";


// Веб-сервер на порту 80
EthernetServer server(80);
EthernetClient client;

byte mac[] = { 0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED };
IPAddress ip(192, 168, 0, 121);        // Статический IP устройства
IPAddress gateway(192, 168, 0, 1);     // Шлюз (роутер)
IPAddress subnet(255, 255, 255, 0);    // Маска подсети
// IPAddress dns(8, 8, 8, 8);          // DNS (опционально)

// HTML-страница в PROGMEM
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
<a href='/reset_w5500' class='btn btn-red' onclick="alert('Устройство будет перезагружено');return true;">🔄 Перезагрузить W5500</a>
<a href='/reset_esp32' class='btn btn-red' onclick="alert('Устройство будет перезагружено');return true;">🔄 Перезагрузить ESP32</a>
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

SemaphoreHandle_t xMutex = NULL;  // Create a mutex object


void setup() {
  Serial.begin(115200); 
  
  Serial.println("START PROGRAM");

  Wire.begin();

  pinMode(TEN_PIN, OUTPUT);

  // Настройка термостата
  data.temp_cam_target = 5.0;
  PID.setLimits(0, 150);           // 0 - 255
  PID.setpoint = data.temp_cam_target;  // заданное значение для поддержания температуры
  PID.setDt(period);               // задание периода подстройки


  // Cначала выключаем ОБА CS вручную
  pinMode(W5500_CS, OUTPUT);
  pinMode(W5500_RST, OUTPUT);
  pinMode(SD_CS, OUTPUT);
  digitalWrite(W5500_CS, HIGH); // деактивируем W5500
  digitalWrite(SD_CS, HIGH);    // деактивируем SD
  delay(10);

  // Инициализация SPI (VSPI: 18-SCK, 19-MISO, 23-MOSI)
  SPI.begin();

  // Инициализация SD-card
  if (!SD.begin(SD_CS)) {
      Serial.println("Failed to mount SD file system");
      delay(10);
  } else {
    Serial.println("mount SD ok");
    delay(500);
  }
  uint8_t cardType = SD.cardType();
  if (cardType == CARD_NONE) {
      Serial.println("No SD card attached");
      delay(10);
  }
  uint64_t cardSize = SD.cardSize() / (1024 * 1024);
  Serial.printf("SD Card Size: %lluMB\n", cardSize);

  // перед ETH — убедимся, что SD молчит
  digitalWrite(SD_CS, HIGH);
  delayMicroseconds(2); // пауза для стабилизации


  //Ethernet
  Serial.print("Init W5500... ");
  Ethernet.init(W5500_CS);
  Ethernet.begin(mac, ip);
  server.begin();
  Serial.println("IP: " + Ethernet.localIP().toString());

  Serial.println("HTTP server started");


  // Инициализация the RTC
  Serial.println("initialize the RTC");
  if (!rtc1307.begin()) {
    Serial.println("Не найден RTC DS1307!");
    
  }
  if (!rtc1307.isrunning()) {
    Serial.println("RTC не запущен — устанавливаем время");
    rtc1307.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }
  // locate devices on the bus
  sensor_ten.begin();
  sensor_amb.begin();
  sensor_cam.begin();
  sensor_box.begin();

  if (!sensor_ten.getAddress(thermometer1, 0)) Serial.println("Unable to find address for Device 1");
  if (!sensor_amb.getAddress(thermometer2, 0)) Serial.println("Unable to find address for Device 2");
  if (!sensor_cam.getAddress(thermometer3, 0)) Serial.println("Unable to find address for Device 3");
  if (!sensor_box.getAddress(thermometer4, 0)) Serial.println("Unable to find address for Device 4");

  Serial.print("Device 1 Address: "); printAddress(thermometer1);
  Serial.print("Device 2 Address: "); printAddress(thermometer2); 
  Serial.print("Device 3 Address: "); printAddress(thermometer3);
  Serial.print("Device 4 Address: "); printAddress(thermometer4);

  sensor_ten.setResolution(12);
  sensor_amb.setResolution(12);
  sensor_cam.setResolution(12);
  sensor_box.setResolution(12);


  delay(500);

  // Инициализация MPU9250
  //mpu_init();


  xMutex = xSemaphoreCreateMutex();  // crete a mutex object

  // FreeRTOS-задачи
  xTaskCreatePinnedToCore (
    tempMeasure,     // Function to implement the task
    "TempMeasure",   // Name of the task
    10000,      // Stack size in bytes
    NULL,      // Task input parameter
    10,         // Priority of the task
    NULL,      // Task handle.
    0          // Core where the task should run
  );
  xTaskCreatePinnedToCore (
    sd_write,     // Function to implement the task
    "SDwrite",   // Name of the task
    10000,      // Stack size in bytes
    NULL,      // Task input parameter
    10,         // Priority of the task
    NULL,      // Task handle.
    0          // Core where the task should run
  );
  xTaskCreatePinnedToCore (
    termocontrol,     // Function to implement the task
    "TermoConrol",   // Name of the task
    1000,      // Stack size in bytes
    NULL,      // Task input parameter
    10,         // Priority of the task
    NULL,      // Task handle.
    0          // Core where the task should run
  );
  xTaskCreatePinnedToCore (
    webTask,     // Function to implement the task
    "webTask",   // Name of the task
    10000,      // Stack size in bytes
    NULL,      // Task input parameter
    10,         // Priority of the task
    NULL,      // Task handle.
    0          // Core where the task should run
  );
    xTaskCreatePinnedToCore (
    currentTimeTask,     // Function to implement the task
    "currentTimeTask",   // Name of the task
    1000,      // Stack size in bytes
    NULL,      // Task input parameter
    10,         // Priority of the task
    NULL,      // Task handle.
    0          // Core where the task should run
  );
  delay(500);
}

void loop() {
/*
  if (Serial.available()) {
    SerialInput = Serial.readString();
    Serial.println(SerialInput);
    if(SerialInput == "off\n") { 
      pusk = 0;
    }
    if(SerialInput == "on\n") {
      pusk = 1;
    }
    if(SerialInput == "graph\n") {
      graph = 1;
    }
    if(SerialInput == "monitor\n") {
      graph = 0;
    }
  }
*/
}


// Вспомогательная функция: отправить PROGMEM-строку клиенту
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
// Обработка запроса /reset → перезагрузка
void handleResetW5500(EthernetClient &client) {
  client.println("HTTP/1.1 200 OK");
  client.println("Content-Type: text/plain; charset=utf-8");
  client.println("Connection: close");
  client.println("Content-Length: 22");
  client.println();
  client.println("Перезагрузка через 2с");

  // Даём время на отправку ответа клиенту
  delay(2000);


  // АППАРАТНЫЙ СБРОС (если пин RST подключён)
  #if defined(W5500_RST)
    pinMode(W5500_RST, OUTPUT);
    digitalWrite(W5500_RST, LOW);   // Активный низкий уровень сброса
    delay(200);
    digitalWrite(W5500_RST, HIGH);  // Отпускаем сброс
    delay(500);
    Serial.println("[ETHERNET] Аппаратный сброс W5500 выполнен");
  #else
    Serial.println("[ETHERNET] Аппаратный сброс недоступен (пин RST не определён)");
  #endif

  // 3. ПЕРЕИНИЦИАЛИЗАЦИЯ СЕТЕВОГО СТЕКА
  digitalWrite(SD_CS, HIGH);  // Гарантируем, что SD не мешает
  delayMicroseconds(10);
  
  Ethernet.init(W5500_CS);
  Ethernet.begin(mac, ip);  // Полная переинициализация
  
  // 4. ПЕРЕЗАПУСК СЕРВЕРА
  server.begin();
  
  Serial.print("[ETHERNET] Новый IP: ");
  Serial.println(Ethernet.localIP());

  Serial.println("[ETHERNET] Сетевое соединение восстановлено\n");
}
// Обработка запроса /reset → перезагрузка
void handleResetESP32(EthernetClient &client) {
  client.println("HTTP/1.1 200 OK");
  client.println("Content-Type: text/plain; charset=utf-8");
  client.println("Connection: close");
  client.println("Content-Length: 22");
  client.println();
  client.println("Перезагрузка ESP32 через 2с");

  // Даём время на отправку ответа клиенту
  delay(2000);
  ESP.restart();  // Аппаратная перезагрузка ESP32
}
// Обработка запроса /data → JSON
void handleData(EthernetClient &client) {
  // Копируем volatile-данные
  float c = data.temp_cam_target;
  float t = data.temp_cam_current;
  float h = data.temp_ten_current;
  float a = data.temp_cam_error;

  char json[128];
  int len = snprintf(json, sizeof(json),
                     "{\"c\":%.1f,\"t\":%.1f,\"h\":%.1f,\"a\":%.1f}",
                     c, t, h, a);

  client.println("HTTP/1.1 200 OK");
  client.println("Content-Type: application/json; charset=utf-8");
  client.println("Connection: close");
  client.print("Content-Length: ");
  client.println(len);
  client.println(); // пустая строка — конец заголовков
  client.print(json);
}
// Обработка корня / → HTML
void handleRoot(EthernetClient &client) {
  // Считаем длину INDEX_HTML (без завершающего \0)
  size_t len = 0;
  while (pgm_read_byte(&INDEX_HTML[len]) != 0) len++;

  client.println("HTTP/1.1 200 OK");
  client.println("Content-Type: text/html; charset=utf-8");
  client.println("Connection: close");
  client.print("Content-Length: ");
  client.println(len);
  client.println(); // конец заголовков

  sendProgmem(client, INDEX_HTML);
}
// Парсим запрос и вызываем нужный обработчик
void handleRequest(EthernetClient &client) {
  String request = client.readStringUntil('\n'); // до \n (конец строки запроса)
  request.trim();

  // Пример: "GET /reset HTTP/1.1"
  if (request.startsWith("GET /reset_w5500 ")) {
    handleResetW5500(client);
    return;  // перезагрузка уже выполнена внутри функции
  } 
    else if (request.startsWith("GET /reset_esp32 ")) {
    handleResetESP32(client);
  } 
  else if (request.startsWith("GET /data ")) {
    handleData(client);
  } 
  else if (request.startsWith("GET / ") || request.startsWith("GET /?")) {
    handleRoot(client);
  } 
  else {  
    // 404
    client.println("HTTP/1.1 404 Not Found");
    client.println("Content-Type: text/plain");
    client.println("Connection: close");
    client.println();
    client.println("404 Not Found");
  }
}


// Дополниьтельные функции
void printData(void){
  Serial.print(SerialInput);
  Serial.print("Время после запуска:          ");  Serial.print(currentTime/1000);         Serial.println(" сек.");
  Serial.print("Температура на улице:         ");  Serial.print(data.temp_amb_current);    Serial.println(" °C");
  Serial.print("Температура в бокса:          ");  Serial.print(data.temp_box_current);    Serial.println(" °C");  
  Serial.print("Целевая температура:          ");  Serial.print(data.temp_cam_target);     Serial.println(" °C");
  Serial.print("Температура камеры:           ");  Serial.print(data.temp_cam_current);    Serial.println(" °C");
  Serial.print("Ошибка по температуре:        ");  Serial.print(data.temp_cam_error);      Serial.println(" °C");
  Serial.print("Температура нагревателя:      ");  Serial.print(data.temp_ten_current);    Serial.println(" °C");
  Serial.print("Значение PID-регулятора:      ");  Serial.println(data.pid_output);                 
  Serial.print("Текущее время:                ");  Serial.print(get_time());               Serial.println(" сек.");

  //mpu_print();
}
void printGraghData(void){
  //Serial.println("T_cam, T_error, T_lens, PID_out, T_ten");
  Serial.println("T_cam, T_target, T_box");


  Serial.print(data.temp_cam_current);
  Serial.print(',');
  Serial.print(data.temp_cam_target);
  Serial.print(',');
  Serial.print(data.temp_box_current);
  //Serial.print(',');
  //Serial.print(',');
  //Serial.print(data.pid_output);
  //Serial.print(',');
  //Serial.print(data.temp_ten_current); 
  Serial.println();
}
void write_SD(DATA *data) {
  String name = get_file_name() + ".txt";
  //  String name = "test1.txt";

  appendFile(SD, name.c_str(), data);
}
String get_time(void) {
  String str;
  // get the current time
  DateTime now = rtc1307.now();

  if (now.hour() < 10) str += "0" + String(now.hour());
  else str += String(now.hour());  // 00-23
  str += ':';
  if (now.minute() < 10) str += "0" + String(now.minute());
  else str += String(now.minute());  // 00-59
  str += ':';
  if (now.second() < 10) str += "0" + String(now.second());
  else str += String(now.second());  // 00-59

  return str;
}
String get_file_name(void) {
  String str = "/";
  // get the current time
  DateTime now = rtc1307.now();


  if (now.day() < 10) str += "0" + String(now.day());
  else str += String(now.day());  // 01-31

  if (now.month() < 10) str += "0" + String(now.month());
  else str += String(now.month());  // 01-12

  str += "20";
  str += String(now.year());  // 00-99
  str += String("_");
  str += String(data.temp_cam_target);
  str += String("_");
  str += String(KP);
  str += String("_");
  str += String(KI);
  str += String("_");
  str += String(KD);
  return str;
}
void printAddress(uint8_t* deviceAddress){
  for (uint8_t i = 0; i < 8; i++)
  {
    // zero pad the address if necessary
    if (deviceAddress[i] < 16) Serial.print("0");
    Serial.print(deviceAddress[i], HEX);
  }
  Serial.println();
}
void appendFile(fs::FS &fs, const char *path, DATA *data) {
  // Serial.printf("Appending to file: %s\n", path);
  record =  "ct ";
  record += get_time();                      
  record += " st ";
  record += currentTime/1000;                
  record += " tamb ";                        
  record += String(data->temp_amb_current);  
  record += " tbox ";                          
  record += String(data->temp_box_current); 
  record += " tcam ";                        
  record += String(data->temp_cam_current);  
  record += " te ";                          
  record += String(data->temp_cam_error); 
  record += " thot ";                          
  record += String(data->temp_ten_current);  
  record += " PID ";                        
  record += String(data->pid_output);              
  record += " angX ";                         
  record += String(data->angle_x);                  
  record += " angY ";                         
  record += String(data->angle_y);                
  record += " angZ ";                         
  record += String(data->angle_z);             
  record += " pitch ";                         
  record += String(data->pitch);             
  record += " roll ";                         
  record += String(data->roll);                  
  record += "\r";
  //Serial.print("record = ");
  //Serial.println(record);  // вывести

  File file = fs.open(path, FILE_APPEND);
  if (!file) {
    Serial.println("Failed to open file for appending");
    return;
  }

  file.print(record);

  file.close();
}


// FreeRTOS-задачи
void currentTimeTask(void* pvParameters){
  unsigned long updateTimerControl = 0;
  while(1){
    if (xSemaphoreTake (xMutex, portMAX_DELAY)) {  // take the mutex
      currentTime = millis();
      xSemaphoreGive (xMutex);  // release the mutex
    }
  }
}
void termocontrol(void* pvParameters){
  unsigned long updateTimerControl = 0;
  while(1){
    if (xSemaphoreTake (xMutex, portMAX_DELAY)) {  // take the mutex
      if (pusk) {
        if (currentTime - updateTimerControl >= updateIntervalControl) {
          PID.input = data.temp_cam_current;      // на вход пид-регулятора направляем значение с сенсора DS18B20 в боксе,
          PID.getResult();
          data.pid_output = PID.output;           // выполняем расчет ПИД-регулятора
          analogWrite(TEN_PIN, data.pid_output);  // передаем результат на генерацию шим сигнала
          
          if(graph){
            printGraghData();  
          } else{
            printData();
          }
        }
      }
      xSemaphoreGive (xMutex);  // release the mutex
    }
  }
}
void sd_write(void* pvParameters){
  unsigned long updateTimerSD = 0;
  while(1){
    if (xSemaphoreTake (xMutex, portMAX_DELAY)) {  // take the mutex
      if (currentTime - updateTimerSD >= updateIntervalSD) {
        updateTimerSD = currentTime;
        write_SD(&data);
      }
      xSemaphoreGive (xMutex);  // release the mutex
    }
  }
}
void tempMeasure(void* pvParameters){
  unsigned long updateTimerTemp = 0;
  while(1) {
    if (xSemaphoreTake (xMutex, portMAX_DELAY)) {  // take the mutex
      if (currentTime - updateTimerTemp >= updateIntervalTemp) {
        sensor_cam.requestTemperatures();
        sensor_ten.requestTemperatures();
        sensor_box.requestTemperatures();
        sensor_amb.requestTemperatures();
        data.temp_cam_current = sensor_cam.getTempCByIndex(0);
        data.temp_ten_current = sensor_ten.getTempCByIndex(0);
        data.temp_box_current = sensor_box.getTempCByIndex(0);
        data.temp_amb_current = sensor_amb.getTempCByIndex(0);
        data.temp_cam_error = data.temp_cam_current - data.temp_cam_target;
      }
      xSemaphoreGive (xMutex);  // release the mutex
    }
  }
}
void webTask(void* pvParameters){
  unsigned long updateTimerTemp = 0;
  while(1) {
    if (xSemaphoreTake (xMutex, portMAX_DELAY)) {  // take the mutex
      client = server.available();
      if (client) {
        // Ждём, пока придёт весь заголовок (обычно < 1 сек)
        unsigned long timeout = millis() + 1000;
        while (client.available() == 0 && millis() < timeout) {
          delay(1);
        }

        if (client.available()) {
          handleRequest(client);
        }
        client.stop();
      }
      xSemaphoreGive (xMutex);  // release the mutex
    }
  }
}