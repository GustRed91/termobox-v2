/*
Название: Главная программа управления боксом стабилизации камеры
Версия: 1.10.0
Плата: ESP32 Dev Module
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
#include "esp_system.h"

// ==================== КОНФИГУРАЦИЯ GPIO ====================
#define W5500_CS    4
#define W5500_RST   34
#define SD_CS       5
#define TEN_PIN     GPIO_NUM_2
#define THERMO_PIN_TEN  GPIO_NUM_14
#define THERMO_PIN_AMB  GPIO_NUM_27
#define THERMO_PIN_CAM  GPIO_NUM_26
#define THERMO_PIN_BOX  GPIO_NUM_25
#define MPU9250_ADDR 0x69

// Интервалы обновления (мс)
#define UPDATE_INTERVAL_CONTROL  1000
#define UPDATE_INTERVAL_SD       1000
#define UPDATE_INTERVAL_TEMP     2000
#define MUTEX_TIMEOUT_MS         20
#define TASK_DELAY_MS            10
#define SERIAL_CHECK_DELAY_MS    50
#define WEB_TIMEOUT_MS           1000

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

typedef struct {
    double lastValidTemp;
    double currentTemp;
    uint16_t invalidCount;
    bool sensorError;
    uint16_t resetCount;
} SensorValidation_t;

SensorValidation_t sensor_ten_val = {0.0, 0.0, 0, false, 0};
SensorValidation_t sensor_amb_val = {0.0, 0.0, 0, false, 0};
SensorValidation_t sensor_cam_val = {0.0, 0.0, 0, false, 0};
SensorValidation_t sensor_box_val = {0.0, 0.0, 0, false, 0};

#define TEMP_JUMP_THRESHOLD 5.0    // Максимальный скачок температуры (°C)
#define MAX_INVALID_COUNT 50       // Максимум ошибок перед сбросом
#define SENSOR_RESET_DELAY 1000    // Задержка после сброса датчика (мс)


// ПИД-регулятор
float KP = 100;
float KI = 0.4;
float KD = 0;
GyverPID PID(KP, KI, KD);
const int PID_PERIOD_MS = 1000;

// Флаги управления
volatile uint8_t pusk = 1;
volatile uint8_t graph = 0;

// Статус конфигурации
bool configLoaded = false;

// Ethernet
EthernetServer server(80);
byte mac[] = { 0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED };
IPAddress ip(192, 168, 120, 124);
IPAddress dns(90, 188, 84, 7);
IPAddress gateway(192, 168, 121, 39);
IPAddress subnet(255, 255, 255, 0);

// 🔧 Мьютекс для защиты общих данных
SemaphoreHandle_t xMutex = NULL;

// Статистика и мониторинг Веба
volatile uint32_t webRequestCount = 0;
volatile uint32_t webErrorCount = 0;
volatile bool webForceReset = false;

// ==================== HTML ИНТЕРФЕЙС (PROGMEM) ====================
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head>
<meta charset='utf-8'>
<title>Термобокс ESP32</title>
<meta name="viewport" content="width=device-width, initial-scale=1">
<style>
body{font-family:sans-serif;text-align:center;margin:15px;background:#f5f7fa}
h2{color:#2c3e50;margin-bottom:5px}
h3{color:#34495e;margin:20px 0 10px}
div{font-size:1.2em;margin:8px 0}
#t{color:#e74c3c;font-weight:bold}
.datetime-box{background:linear-gradient(135deg,#667eea 0%,#764ba2 100%);color:white;padding:15px;border-radius:8px;margin-bottom:20px;box-shadow:0 4px 6px rgba(0,0,0,0.1)}
.datetime-time{font-size:2em;font-weight:bold;margin-bottom:5px}
.datetime-date{font-size:1.1em;opacity:0.9}
.btn{display:inline-block;margin:15px 5px;padding:10px 20px;background:#3498db;color:white;
border:none;border-radius:5px;font-size:16px;cursor:pointer;text-decoration:none}
.btn:hover{background:#2980b9}
.btn-red{background:#e74c3c}
.btn-red:hover{background:#c0392b}
.btn-green{background:#27ae60}
.btn-green:hover{background:#219a52}
.btn-blue{background:#3498db}
.btn-blue:hover{background:#2980b9}
.btn-orange{background:#f39c12}
.btn-orange:hover{background:#d68910}
.status{background:white;padding:15px;border-radius:8px;box-shadow:0 2px 5px rgba(0,0,0,0.1)}
.input-group{margin:20px 0}
.input-group label{display:block;margin-bottom:5px;font-weight:bold}
.input-group input{padding:10px;font-size:18px;width:120px;text-align:center;border:2px solid #3498db;border-radius:5px}
.input-group input:focus{outline:none;border-color:#2980b9;box-shadow:0 0 5px rgba(52,152,219,0.5)}
.msg{margin:10px;padding:10px;border-radius:5px;display:none}
.msg-success{background:#d4edda;color:#155724}
.msg-error{background:#f8d7da;color:#721c24}
.logs-list{background:white;padding:15px;border-radius:8px;box-shadow:0 2px 5px rgba(0,0,0,0.1);max-height:300px;overflow-y:auto;text-align:left}
.log-item{display:flex;align-items:center;padding:8px 0;border-bottom:1px solid #eee}
.log-item:last-child{border-bottom:none}
.log-checkbox{margin-right:10px;width:18px;height:18px}
.log-name{font-family:monospace;font-size:0.95em;flex:1}
.log-size{color:#7f8c8d;font-size:0.85em;margin:0 10px}
.log-actions{display:flex;gap:5px}
.select-all{margin:10px 0}
.config-info{background:#e8f5e9;padding:10px;border-radius:5px;margin:10px 0;font-size:0.9em;color:#2e7d32}
.pid-section{background:white;padding:20px;border-radius:8px;box-shadow:0 2px 5px rgba(0,0,0,0.1);margin-top:20px;text-align:left}
.pid-inputs{display:flex;gap:15px;justify-content:center;flex-wrap:wrap}
.pid-input{display:flex;flex-direction:column;align-items:center}
.pid-input input{width:80px;text-align:center}
.file-config{background:#fff3cd}
.file-config .log-name{color:#856404}
</style>
</head><body>
<h2>Термобокс — статус</h2>
<div class="datetime-box">
<div class="datetime-time" id="datetime-time">--:--:--</div>
<div class="datetime-date" id="datetime-date">--.--.----</div>
</div>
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
<button class="btn btn-green" onclick="setSetpoint()">Сохранить</button>
</div>

<div class="pid-section">
<h3>Настройки ПИД-регулятора</h3>
<div class="pid-inputs">
<div class="pid-input">
<label for="pid_kp">Kp:</label>
<input type="number" id="pid_kp" step="0.1" value="100">
</div>
<div class="pid-input">
<label for="pid_ki">Ki:</label>
<input type="number" id="pid_ki" step="0.01" value="0.4">
</div>
<div class="pid-input">
<label for="pid_kd">Kd:</label>
<input type="number" id="pid_kd" step="0.1" value="0">
</div>
</div>
<div style="text-align:center;margin-top:15px">
<button class="btn btn-blue" onclick="setPID()">Применить коэффициенты</button>
</div>
</div>

<h3>Файлы на SD-карте</h3>
<div class="select-all">
<label><input type="checkbox" id="selectAll" onchange="toggleAll(this)"> Выбрать все</label>
<span id="selectedCount" style="margin-left:15px;color:#7f8c8d">(0 выбрано)</span>
</div>
<div class="logs-list" id="logsList">
<div>Загрузка списка...</div>
</div>
<div style="margin-top:15px">
<button class="btn btn-blue" onclick="loadLogs()">🔄 Обновить список</button>
<button class="btn btn-orange" onclick="downloadSelected()">⬇️ Скачать выбранные</button>
<button class="btn btn-red" onclick="deleteSelected()">🗑️ Удалить выбранные</button>
</div>
<div style="margin-top:30px">
<a href='/reset_w5500' class='btn btn-red' onclick="return confirm('Перезагрузить W5500?');">🔄 W5500</a>
<a href='/reset_esp32' class='btn btn-red' onclick="return confirm('Перезагрузить ESP32?');">🔄 ESP32</a>
</div>
<script>
let isEditing = false;
let logFiles = [];
const setpointInput = document.getElementById('setpoint');
setpointInput.addEventListener('focus', () => { isEditing = true; });
setpointInput.addEventListener('blur', () => { isEditing = false; });

const u=()=>fetch('/data').then(r=>r.json()).then(d=>{
document.getElementById('c').innerText='Уставка: '+d.c.toFixed(1)+'°C';
document.getElementById('t').innerText='Температура: '+d.t.toFixed(1)+'°C';
document.getElementById('h').innerText='Нагреватель: '+d.h.toFixed(1)+'°C';
document.getElementById('a').innerText='Ошибка: '+(d.a>=0?'+':'')+d.a.toFixed(1)+'°C';
if (!isEditing) setpointInput.value = d.c.toFixed(1);
}).catch(()=>document.body.innerHTML='<h2>⚠️ Связь потеряна</h2>');

const loadPID=()=>fetch('/pid').then(r=>r.json()).then(d=>{
document.getElementById('pid_kp').value=d.kp;
document.getElementById('pid_ki').value=d.ki;
document.getElementById('pid_kd').value=d.kd;
}).catch(e=>console.log("PID load error:",e));

const updateDateTime=()=>fetch('/datetime').then(r=>r.json()).then(d=>{
document.getElementById('datetime-time').innerText=d.time;
document.getElementById('datetime-date').innerText=d.date;
}).catch(e=>{
console.log("DateTime error:",e);
});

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
isEditing = false;
u();
}else{
showMessage('❌ Ошибка установки','error');
}
})
.catch(()=>showMessage('❌ Ошибка связи','error'));
};

const setPID=()=>{
const kp=parseFloat(document.getElementById('pid_kp').value);
const ki=parseFloat(document.getElementById('pid_ki').value);
const kd=parseFloat(document.getElementById('pid_kd').value);
if(isNaN(kp)||isNaN(ki)||isNaN(kd)){
showMessage('❌ Все коэффициенты должны быть числами','error');
return;
}
fetch('/pid?kp='+kp+'&ki='+ki+'&kd='+kd)
.then(r=>r.text())
.then(d=>{
if(d.includes('OK')){
showMessage('✅ Коэффициенты ПИД обновлены','success');
}else{
showMessage('❌ Ошибка обновления','error');
}
})
.catch(()=>showMessage('❌ Ошибка связи','error'));
};

const loadLogs=()=>{
fetch('/logs')
.then(r=>r.json())
.then(d=>{
logFiles = d.files || [];
const list=document.getElementById('logsList');
const countEl=document.getElementById('selectedCount');
if(d.error){
list.innerHTML='<div style="color:#e74c3c">❌ Ошибка: '+d.error+'</div>';
countEl.innerText='(0 выбрано)';
return;
}
if(logFiles.length===0){
list.innerHTML='<div>📭 Нет файлов</div>';
countEl.innerText='(0 выбрано)';
return;
}
let html='';
logFiles.forEach((f, idx)=>{
const sizeKB=(f.size/1024).toFixed(1);
const isConfig=f.name==='config.json';
const icon=isConfig?'⚙️':'📄';
const configClass=isConfig?'file-config':'';
const canDelete=!isConfig;
html+=`<div class="log-item ${configClass}">
${canDelete?'<input type="checkbox" class="log-checkbox" data-name="'+f.name+'" onchange="updateCount()">':'<span style="width:18px;margin-right:10px">🔒</span>'}
<span class="log-name">${icon} ${f.name}</span>
<span class="log-size">${sizeKB} KB</span>
<div class="log-actions">
<a href="/download?file=${encodeURIComponent(f.name)}" class="btn btn-blue" style="margin:0;padding:5px 12px;font-size:14px">⬇️</a>
${canDelete?'<button class="btn btn-red" style="margin:0;padding:5px 12px;font-size:14px" onclick="deleteFile(\''+f.name+'\')">🗑️</button>':''}
</div>
</div>`;
});
list.innerHTML=html;
updateCount();
})
.catch(e=>{
document.getElementById('logsList').innerHTML='<div style="color:#e74c3c">❌ Ошибка загрузки списка</div>';
document.getElementById('selectedCount').innerText='(0 выбрано)';
console.log("Logs error:",e);
});
};

const deleteFile=(name)=>{
if(!confirm(`Удалить файл ${name}?`)){
return;
}
fetch('/delete?file='+encodeURIComponent(name))
.then(r=>r.text())
.then(d=>{
if(d.includes('OK')){
showMessage('✅ Файл удалён','success');
loadLogs();
}else{
showMessage('❌ Ошибка удаления','error');
}
})
.catch(()=>showMessage('❌ Ошибка связи','error'));
};

const toggleAll=(chk)=>{
document.querySelectorAll('.log-checkbox').forEach(cb=>{
cb.checked = chk.checked;
});
updateCount();
};

const updateCount=()=>{
const count = document.querySelectorAll('.log-checkbox:checked').length;
document.getElementById('selectedCount').innerText=`(${count} выбрано)`;
};

const getSelectedFiles=()=>{
const selected = [];
document.querySelectorAll('.log-checkbox:checked').forEach(cb=>{
selected.push(cb.getAttribute('data-name'));
});
return selected;
};

const deleteSelected=()=>{
const selected = getSelectedFiles();
if(selected.length === 0){
showMessage('⚠️ Выберите файлы для удаления','error');
return;
}
if(!confirm(`Удалить ${selected.length} файл(ов)?`)){
return;
}
showMessage('⏳ Удаление...','success');
fetch('/bulk-delete', {
method: 'POST',
headers: {'Content-Type': 'application/json'},
body: JSON.stringify({files: selected})
})
.then(r=>r.json())
.then(d=>{
if(d.deleted > 0){
showMessage(`✅ Удалено: ${d.deleted}, Ошибок: ${d.failed}`,'success');
loadLogs();
}else{
showMessage('❌ Ошибка удаления','error');
}
})
.catch(e=>{
showMessage('❌ Ошибка связи','error');
console.log("Delete error:",e);
});
};

const downloadSelected=()=>{
const selected = getSelectedFiles();
if(selected.length === 0){
showMessage('⚠️ Выберите файлы для скачивания','error');
return;
}
showMessage(`⏳ Скачивание ${selected.length} файл(ов)...`,'success');
selected.forEach((name, idx)=>{
setTimeout(()=>{
window.open(`/download?file=${encodeURIComponent(name)}`, '_blank');
}, idx * 500);
});
};

const showMessage=(text,type)=>{
const msg=document.getElementById('msg');
msg.innerText=text;
msg.className='msg msg-'+type;
msg.style.display='block';
setTimeout(()=>msg.style.display='none',3000);
};

u();
updateDateTime();
loadPID();
loadLogs();
setInterval(u,2000);
setInterval(updateDateTime,500);
setInterval(loadLogs,30000);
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

String get_date(void) {
    String str;
    DateTime now = rtc1307.now();
    if (now.day() < 10) str += "0" + String(now.day());
    else str += String(now.day());
    str += '.';
    if (now.month() < 10) str += "0" + String(now.month());
    else str += String(now.month());
    str += '.';
    str += String(now.year());
    return str;
}

String get_file_name(void) {
    String str = "/";
    DateTime now = rtc1307.now();
    if (now.day() < 10) str += "0" + String(now.day());
    else str += String(now.day());
    if (now.month() < 10) str += "0" + String(now.month());
    else str += String(now.month());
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

// 🔧 Новая функция: сброс датчика температуры
void resetTemperatureSensor(OneWire* ds, DallasTemperature* sensor, const char* sensorName) {
    Serial.printf("[SENSOR] 🔁 Resetting %s sensor...\n", sensorName);
    ds->reset();
    vTaskDelay(pdMS_TO_TICKS(SENSOR_RESET_DELAY));
    sensor->begin();
    sensor->setResolution(12);
    vTaskDelay(pdMS_TO_TICKS(200));
}

// 🔧 Новая функция: валидация показания датчика
bool validateTemperature(SensorValidation_t* sensorVal, double newTemp, const char* sensorName) {
    // Первое измерение - принимаем как есть
    if (sensorVal->lastValidTemp == 0.0 && sensorVal->invalidCount == 0 && sensorVal->resetCount == 0) {
        sensorVal->lastValidTemp = newTemp;
        sensorVal->currentTemp = newTemp;
        return true;
    }
    
    // Проверка на скачок температуры
    double diff = abs(newTemp - sensorVal->lastValidTemp);
    
    if (diff > TEMP_JUMP_THRESHOLD) {
        sensorVal->invalidCount++;
        Serial.printf("[SENSOR] ⚠️ %s: Jump detected! Diff=%.1f°C (Count: %u/%u)\n", 
                      sensorName, diff, sensorVal->invalidCount, MAX_INVALID_COUNT);
        
        // Если слишком много ошибок - сброс датчика
        if (sensorVal->invalidCount >= MAX_INVALID_COUNT) {
            Serial.printf("[SENSOR] ❌ %s: Too many invalid readings! Resetting...\n", sensorName);
            sensorVal->sensorError = true;
            sensorVal->invalidCount = 0;
            sensorVal->resetCount++;
            return false;
        }
        return false;
    }
    
    // Температура в норме
    sensorVal->invalidCount = 0;
    sensorVal->lastValidTemp = newTemp;
    sensorVal->currentTemp = newTemp;
    sensorVal->sensorError = false;
    return true;
}


// ==================== CONFIG MANAGEMENT (SD ONLY) ====================
bool saveConfigToSD() {
    if (!SD.exists("/")) {
        Serial.println("[CONFIG] ❌ SD card not available");
        return false;
    }
    
    File configFile = SD.open("/config.json", FILE_WRITE);
    if (!configFile) {
        Serial.println("[CONFIG] ❌ Failed to open config.json for writing");
        return false;
    }
    
    StaticJsonDocument<512> doc;
    doc["setpoint"] = data.temp_cam_target;
    doc["kp"] = KP;
    doc["ki"] = KI;
    doc["kd"] = KD;
    doc["pusk"] = pusk;
    doc["graph"] = graph;
    
    if (serializeJson(doc, configFile) == 0) {
        Serial.println("[CONFIG] ❌ Failed to write to config.json");
        configFile.close();
        return false;
    }
    
    configFile.close();
    Serial.println("[CONFIG] ✅ Config saved to SD card");
    return true;
}

bool loadConfigFromSD() {
    if (!SD.exists("/config.json")) {
        Serial.println("[CONFIG] ⚠️ config.json not found on SD");
        return false;
    }
    
    File configFile = SD.open("/config.json", FILE_READ);
    if (!configFile) {
        Serial.println("[CONFIG] ❌ Failed to open config.json for reading");
        return false;
    }
    
    StaticJsonDocument<512> doc;
    DeserializationError error = deserializeJson(doc, configFile);
    configFile.close();
    
    if (error) {
        Serial.printf("[CONFIG] ❌ JSON parse error: %s\n", error.c_str());
        return false;
    }
    
    if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
        data.temp_cam_target = doc["setpoint"] | 30.0;
        KP = doc["kp"] | 100.0;
        KI = doc["ki"] | 0.4;
        KD = doc["kd"] | 0.0;
        pusk = doc["pusk"] | 1;
        graph = doc["graph"] | 0;
        
        PID.setpoint = data.temp_cam_target;
        PID.Kp = KP;
        PID.Ki = KI;
        PID.Kd = KD;
        
        xSemaphoreGive(xMutex);
        
        Serial.println("[CONFIG] ✅ Config loaded from SD card");
        Serial.printf("[CONFIG] Setpoint: %.1f, KP: %.1f, KI: %.2f, KD: %.1f\n", 
                      data.temp_cam_target, KP, KI, KD);
        return true;
    }
    
    return false;
}

void initConfig() {
    Serial.println("[CONFIG] Initializing configuration...");
    
    if (loadConfigFromSD()) {
        configLoaded = true;
        return;
    }
    
    Serial.println("[CONFIG] Using default values");
    if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
        data.temp_cam_target = 30.0;
        KP = 100.0;
        KI = 0.4;
        KD = 0.0;
        pusk = 1;
        graph = 0;
        PID.setpoint = data.temp_cam_target;
        PID.Kp = KP;
        PID.Ki = KI;
        PID.Kd = KD;
        xSemaphoreGive(xMutex);
    }
    
    saveConfigToSD();
    configLoaded = true;
}

// ==================== ETHERNET RECOVERY ====================
void resetEthernetHardware() {
    Serial.println("[ETH] Hardware reset W5500...");
#if defined(W5500_RST)
    pinMode(W5500_RST, OUTPUT);
    digitalWrite(W5500_RST, LOW);
    delay(200);
    digitalWrite(W5500_RST, HIGH);
    delay(500);
#endif
    digitalWrite(SD_CS, HIGH);
    delayMicroseconds(10);
    Ethernet.init(W5500_CS);
    Ethernet.begin(mac, ip, dns, gateway);
    delay(500);
    server.begin();
    Serial.print("[ETH] New IP: ");
    Serial.println(Ethernet.localIP());
    webErrorCount = 0;
}

void checkEthernetHealth() {
    IPAddress localIP = Ethernet.localIP();
    if (localIP[0] == 0) {
        Serial.println("[ETH] ❌ Link lost! Attempting recovery...");
        webErrorCount++;
        if (webErrorCount > 3) {
            resetEthernetHardware();
        }
    }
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
    client.stop();
    delay(2000);
    resetEthernetHardware();
}

void handleResetESP32(EthernetClient &client) {
    client.println("HTTP/1.1 200 OK");
    client.println("Content-Type: text/plain; charset=utf-8");
    client.println("Connection: close");
    client.println("Content-Length: 25");
    client.println();
    client.println("ESP32 перезагрузка...");
    client.stop();
    delay(2000);
    ESP.restart();
}

void handleSetpoint(EthernetClient &client, String request) {
    if (xMutex == NULL) {
        client.println("HTTP/1.1 503 Service Unavailable");
        client.println("Content-Type: text/plain");
        client.println("Connection: close");
        client.println("Content-Length: 25");
        client.println();
        client.print("ERROR: System busy");
        return;
    }
    
    float newValue = 0;
    bool valid = false;
    int valuePos = request.indexOf("value=");
    if (valuePos >= 0) {
        String valueStr = request.substring(valuePos + 6);
        int endPos = valueStr.indexOf(' ');
        if (endPos >= 0) valueStr = valueStr.substring(0, endPos);
        endPos = valueStr.indexOf('&');
        if (endPos >= 0) valueStr = valueStr.substring(0, endPos);
        endPos = valueStr.indexOf('\r');
        if (endPos >= 0) valueStr = valueStr.substring(0, endPos);
        endPos = valueStr.indexOf('\n');
        if (endPos >= 0) valueStr = valueStr.substring(0, endPos);
        newValue = valueStr.toFloat();
        if (newValue >= TEMP_MIN && newValue <= TEMP_MAX) {
            valid = true;
        }
    }

    if (valid && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
        data.temp_cam_target = newValue;
        PID.setpoint = newValue;
        xSemaphoreGive(xMutex);
        saveConfigToSD();
        
        Serial.printf("[WEB] ✅ Setpoint updated: %.1f°C (saved)\n", newValue);
        String response = "OK: " + String(newValue, 1);
        client.println("HTTP/1.1 200 OK");
        client.println("Content-Type: text/plain; charset=utf-8");
        client.println("Connection: close");
        client.print("Content-Length: ");
        client.println(response.length());
        client.println();
        client.print(response);
    } else {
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

void handlePID(EthernetClient &client, String request) {
    if (xMutex == NULL) {
        client.println("HTTP/1.1 503 Service Unavailable");
        client.println("Content-Type: text/plain");
        client.println("Connection: close");
        client.println("Content-Length: 25");
        client.println();
        client.print("ERROR: System busy");
        return;
    }
    
    if (request.indexOf("kp=") >= 0) {
        float newKP = 0, newKI = 0, newKD = 0;
        int kpPos = request.indexOf("kp=");
        int kiPos = request.indexOf("ki=");
        int kdPos = request.indexOf("kd=");
        
        if (kpPos >= 0) {
            String val = request.substring(kpPos + 3);
            int endPos = val.indexOf('&');
            if (endPos >= 0) val = val.substring(0, endPos);
            newKP = val.toFloat();
        }
        if (kiPos >= 0) {
            String val = request.substring(kiPos + 3);
            int endPos = val.indexOf('&');
            if (endPos >= 0) val = val.substring(0, endPos);
            newKI = val.toFloat();
        }
        if (kdPos >= 0) {
            String val = request.substring(kdPos + 3);
            int endPos = val.indexOf('&');
            if (endPos >= 0) val = val.substring(0, endPos);
            newKD = val.toFloat();
        }
        
        if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
            KP = newKP;
            KI = newKI;
            KD = newKD;
            PID.Kp = KP;
            PID.Ki = KI;
            PID.Kd = KD;
            xSemaphoreGive(xMutex);
            saveConfigToSD();
            
            Serial.printf("[WEB] ✅ PID updated: KP=%.1f, KI=%.2f, KD=%.1f\n", KP, KI, KD);
            String response = "OK";
            client.println("HTTP/1.1 200 OK");
            client.println("Content-Type: text/plain; charset=utf-8");
            client.println("Connection: close");
            client.print("Content-Length: ");
            client.println(response.length());
            client.println();
            client.print(response);
        } else {
            String response = "ERROR: Mutex timeout";
            client.println("HTTP/1.1 500 Internal Server Error");
            client.println("Content-Type: text/plain; charset=utf-8");
            client.println("Connection: close");
            client.print("Content-Length: ");
            client.println(response.length());
            client.println();
            client.print(response);
        }
    } else {
        float cKP = 0, cKI = 0, cKD = 0;
        if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
            cKP = KP;
            cKI = KI;
            cKD = KD;
            xSemaphoreGive(xMutex);
        }
        char json[64];
        int len = snprintf(json, sizeof(json), "{\"kp\":%.1f,\"ki\":%.2f,\"kd\":%.1f}", cKP, cKI, cKD);
        client.println("HTTP/1.1 200 OK");
        client.println("Content-Type: application/json; charset=utf-8");
        client.println("Connection: close");
        client.print("Content-Length: ");
        client.println(len);
        client.println();
        client.print(json);
    }
}

// Обработчик: список файлов
void handleLogsList(EthernetClient &client) {
    client.println("HTTP/1.1 200 OK");
    client.println("Content-Type: application/json; charset=utf-8");
    client.println("Connection: close");
    String json = "{\"files\":[";
    bool first = true;
    File root = SD.open("/");
    if (!root) {
        client.println("Content-Length: 15");
        client.println();
        client.print("{\"error\":\"SD\"}");
        return;
    }
    File file = root.openNextFile();
    int count = 0;
    while (file && count < 100) {  // Увеличено до 100 файлов
        String name = file.name();
        if (!file.isDirectory()) {
            // 🔧 УБРАН ФИЛЬТР .txt - показываем ВСЕ файлы
            if (!first) json += ",";
            first = false;
            size_t size = file.size();
            json += "{\"name\":\"" + name + "\",\"size\":" + String(size) + "}";
            count++;
        }
        file = root.openNextFile();
    }
    root.close();
    json += "],\"count\":" + String(count) + "}";
    client.print("Content-Length: ");
    client.println(json.length());
    client.println();
    client.print(json);
    Serial.printf("[WEB] Files list: %d files\n", count);
}

void handleFileDownload(EthernetClient &client, String request) {
    int filePos = request.indexOf("file=");
    if (filePos < 0) {
        client.println("HTTP/1.1 400 Bad Request");
        client.println("Content-Type: text/plain");
        client.println("Connection: close");
        client.println("Content-Length: 20");
        client.println();
        client.print("ERROR: No filename");
        return;
    }
    String filename = request.substring(filePos + 5);
    int endPos = filename.indexOf(' ');
    if (endPos > 0) filename = filename.substring(0, endPos);
    endPos = filename.indexOf('&');
    if (endPos > 0) filename = filename.substring(0, endPos);
    endPos = filename.indexOf('\r');
    if (endPos > 0) filename = filename.substring(0, endPos);

    if (filename.indexOf('/') >= 0 || filename.indexOf("..") >= 0) {
        client.println("HTTP/1.1 403 Forbidden");
        client.println("Content-Type: text/plain");
        client.println("Connection: close");
        client.println("Content-Length: 25");
        client.println();
        client.print("ERROR: Invalid filename");
        return;
    }

    File downloadFile = SD.open("/" + filename, FILE_READ);
    if (!downloadFile || downloadFile.isDirectory()) {
        client.println("HTTP/1.1 404 Not Found");
        client.println("Content-Type: text/plain");
        client.println("Connection: close");
        client.println("Content-Length: 20");
        client.println();
        client.print("ERROR: File not found");
        if (downloadFile) downloadFile.close();
        return;
    }

    size_t fileSize = downloadFile.size();
    client.println("HTTP/1.1 200 OK");
    client.println("Content-Type: text/plain; charset=utf-8");
    client.println("Connection: close");
    client.print("Content-Disposition: attachment; filename=\"");
    client.print(filename);
    client.println("\"");
    client.print("Content-Length: ");
    client.println(fileSize);
    client.println();

    const size_t CHUNK_SIZE = 512;
    uint8_t buffer[CHUNK_SIZE];
    size_t sent = 0;
    while (downloadFile.available() && client.connected()) {
        size_t available = (size_t)downloadFile.available();
        size_t toRead = (available < CHUNK_SIZE) ? available : CHUNK_SIZE;
        size_t read = downloadFile.read(buffer, toRead);
        if (read > 0) {
            size_t written = client.write(buffer, read);
            sent += written;
            if (written < read) break;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    downloadFile.close();
}

// 🔹 Обработчик: удаление файла (с защитой config.json)
void handleFileDelete(EthernetClient &client, String request) {
    int filePos = request.indexOf("file=");
    if (filePos < 0) {
        client.println("HTTP/1.1 400 Bad Request");
        client.println("Content-Type: text/plain");
        client.println("Connection: close");
        client.println("Content-Length: 20");
        client.println();
        client.print("ERROR: No filename");
        return;
    }
    String filename = request.substring(filePos + 5);
    int endPos = filename.indexOf(' ');
    if (endPos > 0) filename = filename.substring(0, endPos);
    endPos = filename.indexOf('\r');
    if (endPos > 0) filename = filename.substring(0, endPos);

    // 🔧 ЗАЩИТА: config.json нельзя удалить через веб
    if (filename == "config.json") {
        Serial.println("[WEB] ❌ Delete blocked: config.json is protected");
        client.println("HTTP/1.1 403 Forbidden");
        client.println("Content-Type: text/plain");
        client.println("Connection: close");
        client.println("Content-Length: 35");
        client.println();
        client.print("ERROR: Cannot delete config.json");
        return;
    }

    if (filename.indexOf('/') >= 0 || filename.indexOf("..") >= 0) {
        client.println("HTTP/1.1 403 Forbidden");
        client.println("Content-Type: text/plain");
        client.println("Connection: close");
        client.println("Content-Length: 25");
        client.println();
        client.print("ERROR: Invalid filename");
        return;
    }

    String fullPath = "/" + filename;
    if (SD.remove(fullPath)) {
        client.println("HTTP/1.1 200 OK");
        client.println("Content-Type: text/plain; charset=utf-8");
        client.println("Connection: close");
        client.println("Content-Length: 15");
        client.println();
        client.print("OK: Deleted");
    } else {
        client.println("HTTP/1.1 500 Internal Server Error");
        client.println("Content-Type: text/plain");
        client.println("Connection: close");
        client.println("Content-Length: 25");
        client.println();
        client.print("ERROR: Delete failed");
    }
}

// 🔹 Обработчик: массовое удаление (с защитой config.json)
void handleBulkDelete(EthernetClient &client) {
    client.setTimeout(1000);
    unsigned long startTime = millis();
    while (client.available() == 0 && millis() - startTime < 1000) {
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    
    int contentLength = 0;
    while (client.available()) {
        String line = client.readStringUntil('\n');
        line.trim();
        if (line.startsWith("Content-Length:")) {
            contentLength = line.substring(15).toInt();
        }
        if (line == "") break;
    }

    int deleted = 0;
    int failed = 0;

    if (contentLength > 0 && contentLength < 2048) {
        String body = client.readStringUntil('\n');
        int filesStart = body.indexOf("[");
        int filesEnd = body.indexOf("]");
        if (filesStart >= 0 && filesEnd > filesStart) {
            String filesStr = body.substring(filesStart + 1, filesEnd);
            int pos = 0;
            while (pos < filesStr.length()) {
                int quoteStart = filesStr.indexOf("\"", pos);
                if (quoteStart < 0) break;
                int quoteEnd = filesStr.indexOf("\"", quoteStart + 1);
                if (quoteEnd < 0) break;
                String filename = filesStr.substring(quoteStart + 1, quoteEnd);
                pos = quoteEnd + 1;
                
                // 🔧 ЗАЩИТА: config.json нельзя удалить
                if (filename == "config.json") {
                    Serial.printf("[WEB] ⚠️ Skipped protected file: %s\n", filename.c_str());
                    failed++;
                    continue;
                }
                
                if (filename.indexOf('/') >= 0 || filename.indexOf("..") >= 0) {
                    failed++;
                    continue;
                }
                if (SD.remove("/" + filename)) {
                    deleted++;
                } else {
                    failed++;
                }
            }
        }
    }

    String response = "{\"deleted\":" + String(deleted) + ",\"failed\":" + String(failed) + "}";
    client.println("HTTP/1.1 200 OK");
    client.println("Content-Type: application/json");
    client.println("Connection: close");
    client.print("Content-Length: ");
    client.println(response.length());
    client.println();
    client.print(response);
}

void handleData(EthernetClient &client) {
    if (xMutex == NULL) {
        client.println("HTTP/1.1 503 Service Unavailable");
        client.println("Content-Type: text/plain");
        client.println("Connection: close");
        client.println("Content-Length: 25");
        client.println();
        client.print("ERROR: System busy");
        return;
    }
    
    float c = 0, t = 0, h = 0, a = 0;
    if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
        c = data.temp_cam_target;
        t = data.temp_cam_current;
        h = data.temp_ten_current;
        a = data.temp_cam_error;
        xSemaphoreGive(xMutex);
    }
    char json[128];
    int len = snprintf(json, sizeof(json), "{\"c\":%.1f,\"t\":%.1f,\"h\":%.1f,\"a\":%.1f}", c, t, h, a);
    client.println("HTTP/1.1 200 OK");
    client.println("Content-Type: application/json; charset=utf-8");
    client.println("Connection: close");
    client.print("Content-Length: ");
    client.println(len);
    client.println();
    client.print(json);
}

void handleDateTime(EthernetClient &client) {
    String timeStr = get_time();
    String dateStr = get_date();
    char json[64];
    int len = snprintf(json, sizeof(json), "{\"time\":\"%s\",\"date\":\"%s\"}", timeStr.c_str(), dateStr.c_str());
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
    client.setTimeout(WEB_TIMEOUT_MS);
    String request = client.readStringUntil('\n');
    request.trim();
    
    if (request.length() == 0) {
        return;
    }

    webRequestCount++;
    Serial.printf("[WEB] Request: '%s' (Heap: %u)\n", request.c_str(), esp_get_free_heap_size());

    if (request.startsWith("GET /reset_w5500")) {
        handleResetW5500(client);
    }
    else if (request.startsWith("GET /reset_esp32")) {
        handleResetESP32(client);
    }
    else if (request.startsWith("GET /setpoint")) {
        handleSetpoint(client, request);
    }
    else if (request.startsWith("GET /pid")) {
        handlePID(client, request);
    }
    else if (request.startsWith("GET /logs")) {
        handleLogsList(client);
    }
    else if (request.startsWith("GET /download")) {
        handleFileDownload(client, request);
    }
    else if (request.startsWith("GET /delete")) {
        handleFileDelete(client, request);
    }
    else if (request.startsWith("POST /bulk-delete")) {
        handleBulkDelete(client);
    }
    else if (request.startsWith("GET /data")) {
        handleData(client);
    }
    else if (request.startsWith("GET /datetime")) {
        handleDateTime(client);
    }
    else if (request.startsWith("GET /") || request.startsWith("GET /?")) {
        handleRoot(client);
    }
    else {
        client.println("HTTP/1.1 404 Not Found");
        client.println("Content-Type: text/plain");
        client.println("Connection: close");
        client.println();
        client.println("404 Not Found");
    }
}

// ==================== FREERTOS ЗАДАЧИ ====================
void currentTimeTask(void* pvParameters) {
    while(1) {
        if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
            currentTime = millis();
            xSemaphoreGive(xMutex);
        }
        vTaskDelay(pdMS_TO_TICKS(TASK_DELAY_MS));
    }
}

void tempMeasure(void* pvParameters) {
    unsigned long lastUpdate = 0;
    unsigned long lastResetTime[4] = {0, 0, 0, 0};  // Время последнего сброса для каждого датчика
    bool needReset[4] = {false, false, false, false};
    
    while(1) {
        if (currentTime - lastUpdate >= UPDATE_INTERVAL_TEMP) {
            // 🔧 Запрос температур со всех датчиков
            sensor_cam.requestTemperatures();
            sensor_ten.requestTemperatures();
            sensor_box.requestTemperatures();
            sensor_amb.requestTemperatures();
            vTaskDelay(pdMS_TO_TICKS(100));
            
            // 🔧 Чтение и валидация температур
            double temp_cam_raw = sensor_cam.getTempCByIndex(0);
            double temp_ten_raw = sensor_ten.getTempCByIndex(0);
            double temp_box_raw = sensor_box.getTempCByIndex(0);
            double temp_amb_raw = sensor_amb.getTempCByIndex(0);
            
            // Проверка на ошибки чтения (DallasTemperature возвращает -127 при ошибке)
            if (temp_cam_raw == -127.0 || temp_cam_raw == -196.6) {
                sensor_cam_val.invalidCount++;
                if (sensor_cam_val.invalidCount >= MAX_INVALID_COUNT && 
                    currentTime - lastResetTime[0] > SENSOR_RESET_DELAY * 2) {
                    needReset[0] = true;
                    lastResetTime[0] = currentTime;
                }
            } else {
                validateTemperature(&sensor_cam_val, temp_cam_raw, "CAM");
            }
            
            if (temp_ten_raw == -127.0 || temp_ten_raw == -196.6) {
                sensor_ten_val.invalidCount++;
                if (sensor_ten_val.invalidCount >= MAX_INVALID_COUNT && 
                    currentTime - lastResetTime[1] > SENSOR_RESET_DELAY * 2) {
                    needReset[1] = true;
                    lastResetTime[1] = currentTime;
                }
            } else {
                validateTemperature(&sensor_ten_val, temp_ten_raw, "TEN");
            }
            
            if (temp_box_raw == -127.0 || temp_box_raw == -196.6) {
                sensor_box_val.invalidCount++;
                if (sensor_box_val.invalidCount >= MAX_INVALID_COUNT && 
                    currentTime - lastResetTime[2] > SENSOR_RESET_DELAY * 2) {
                    needReset[2] = true;
                    lastResetTime[2] = currentTime;
                }
            } else {
                validateTemperature(&sensor_box_val, temp_box_raw, "BOX");
            }
            
            if (temp_amb_raw == -127.0 || temp_amb_raw == -196.6) {
                sensor_amb_val.invalidCount++;
                if (sensor_amb_val.invalidCount >= MAX_INVALID_COUNT && 
                    currentTime - lastResetTime[3] > SENSOR_RESET_DELAY * 2) {
                    needReset[3] = true;
                    lastResetTime[3] = currentTime;
                }
            } else {
                validateTemperature(&sensor_amb_val, temp_amb_raw, "AMB");
            }
            
            // 🔧 Сброс датчиков при необходимости
            if (needReset[0]) {
                resetTemperatureSensor(&DS_Cam, &sensor_cam, "CAM");
                needReset[0] = false;
                sensor_cam_val.invalidCount = 0;
            }
            if (needReset[1]) {
                resetTemperatureSensor(&DS_Ten, &sensor_ten, "TEN");
                needReset[1] = false;
                sensor_ten_val.invalidCount = 0;
            }
            if (needReset[2]) {
                resetTemperatureSensor(&DS_Box, &sensor_box, "BOX");
                needReset[2] = false;
                sensor_box_val.invalidCount = 0;
            }
            if (needReset[3]) {
                resetTemperatureSensor(&DS_Amb, &sensor_amb, "AMB");
                needReset[3] = false;
                sensor_amb_val.invalidCount = 0;
            }
            
            // 🔧 Запись валидированных температур в общую структуру
            if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
                data.temp_cam_current = sensor_cam_val.currentTemp;
                data.temp_ten_current = sensor_ten_val.currentTemp;
                data.temp_box_current = sensor_box_val.currentTemp;
                data.temp_amb_current = sensor_amb_val.currentTemp;
                data.temp_cam_error = data.temp_cam_current - data.temp_cam_target;
                
                // Добавим статус ошибок датчиков для мониторинга
                // (можно добавить новые поля в DATA_t при необходимости)
                
                xSemaphoreGive(xMutex);
            }
            lastUpdate = currentTime;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void termocontrol(void* pvParameters) {
    unsigned long lastControl = 0;
    while(1) {
        bool doControl = false;
        float localTarget = 0, localCurrent = 0;
        uint8_t localPusk = 0;
        if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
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
            if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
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

void sd_write(void* pvParameters) {
    unsigned long lastWrite = 0;
    DATA_t localData;
    while(1) {
        if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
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

void webTask(void* pvParameters) {
    Serial.println("[WEB] Task started");
    unsigned long lastHealthCheck = 0;
    while(1) {
        if (currentTime - lastHealthCheck > 5000) {
            checkEthernetHealth();
            lastHealthCheck = currentTime;
        }

        if (webForceReset) {
            Serial.println("[WEB] Force reset requested");
            resetEthernetHardware();
            webForceReset = false;
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        EthernetClient client = server.available();
        if (client) {
            if (esp_get_free_heap_size() < 10000) {
                Serial.println("[WEB] ⚠️ Low heap! Skipping request.");
                client.stop();
                vTaskDelay(pdMS_TO_TICKS(100));
                continue;
            }

            bool clientHandled = false;
            try {
                handleRequest(client);
                clientHandled = true;
            } catch (...) {
                Serial.println("[WEB] ❌ Exception in handleRequest");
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
        vTaskDelay(pdMS_TO_TICKS(TASK_DELAY_MS));
    }
}

void serialMonitorTask(void* pvParameters) {
String cmd = "";
    Serial.println("\n=== Serial Monitor Ready ===");
    Serial.println("Commands:");
    Serial.println("  on/off       - Start/stop control");
    Serial.println("  graph        - Enable graph mode");
    Serial.println("  monitor      - Disable graph mode");
    Serial.println("  set X.X      - Set temperature setpoint");
    Serial.println("  pid K K K    - Set PID coefficients (KP KI KD)");
    Serial.println("  heap         - Show free heap memory");
    Serial.println("  status       - Show full status");
    Serial.println("  web_reset    - Force restart Web Server/Ethernet");
    Serial.println("  save_config  - Force save config to SD");
    Serial.println("  reset_config - Reset config to defaults");
    Serial.println("  list_files   - List all files on SD");
    Serial.println("  sensors      - Show sensor validation status");  // 🔧 Новая команда
    Serial.println("  reset_sensors- Reset all temperature sensors");  // 🔧 Новая команда
    Serial.println("==========================\n");
    while(1) {
        if (Serial.available()) {
            cmd = Serial.readStringUntil('\n');
            cmd.trim();
            if (cmd.length() > 0) {
                Serial.printf("[CMD] Received: %s\n", cmd.c_str());
                if (cmd == "on") {
                    pusk = 1;
                    saveConfigToSD();
                    Serial.println("✅ Control: ON (saved)");
                }
                else if (cmd == "off") {
                    pusk = 0;
                    saveConfigToSD();
                    Serial.println("⏸️ Control: OFF (saved)");
                }
                else if (cmd == "graph") {
                    graph = 1;
                    saveConfigToSD();
                    Serial.println("📊 Graph mode: ON (saved)");
                }
                else if (cmd == "monitor") {
                    graph = 0;
                    saveConfigToSD();
                    Serial.println("📝 Monitor mode: ON (saved)");
                }
                else if (cmd == "heap") {
                    Serial.printf("💾 Free heap: %u bytes\n", esp_get_free_heap_size());
                    Serial.printf("💾 Min free heap: %u bytes\n", esp_get_minimum_free_heap_size());
                    Serial.printf("🌐 Web Requests: %u, Errors: %u\n", webRequestCount, webErrorCount);
                }
                else if (cmd == "web_reset") {
                    Serial.println("🔄 Force Web Reset...");
                    webForceReset = true;
                }
                else if (cmd == "save_config") {
                    Serial.println("💾 Saving config...");
                    saveConfigToSD();
                    Serial.println("✅ Config saved");
                }
                else if (cmd == "reset_config") {
                    Serial.println("⚠️ Resetting config to defaults...");
                    SD.remove("/config.json");
                    initConfig();
                    Serial.println("✅ Config reset to defaults");
                }
                else if (cmd == "list_files") {
                    Serial.println("\n=== FILES ON SD ===");
                    File root = SD.open("/");
                    if (root) {
                        File file = root.openNextFile();
                        while (file) {
                            if (!file.isDirectory()) {
                                Serial.printf("  📄 %s (%u bytes)\n", file.name(), file.size());
                            }
                            file = root.openNextFile();
                        }
                        root.close();
                    }
                    Serial.println("===================\n");
                }
                else if (cmd == "status") {
                    if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
                        Serial.println("\n=== SYSTEM STATUS ===");
                        Serial.printf("Uptime: %lu sec\n", currentTime/1000);
                        Serial.printf("T_ambient: %.1f°C\n", data.temp_amb_current);
                        Serial.printf("T_box: %.1f°C\n", data.temp_box_current);
                        Serial.printf("T_camera: %.1f°C\n", data.temp_cam_current);
                        Serial.printf("T_heater: %.1f°C\n", data.temp_ten_current);
                        Serial.printf("Setpoint: %.1f°C\n", data.temp_cam_target);
                        Serial.printf("Error: %.1f°C\n", data.temp_cam_error);
                        Serial.printf("PID output: %.1f\n", data.pid_output);
                        Serial.printf("PID gains: KP=%.1f, KI=%.2f, KD=%.1f\n", KP, KI, KD);
                        Serial.printf("Control: %s\n", pusk ? "ON" : "OFF");
                        Serial.printf("Graph mode: %s\n", graph ? "ON" : "OFF");
                        Serial.printf("ETH IP: %s\n", Ethernet.localIP().toString().c_str());
                        Serial.printf("Config: %s\n", configLoaded ? "Loaded" : "Not loaded");
                        Serial.println("=====================\n");
                        xSemaphoreGive(xMutex);
                    } else {
                        Serial.println("⚠️ Cannot access shared data (mutex timeout)");
                    }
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
                            if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
                                KP = k1; KI = k2; KD = k3;
                                PID.Kp = KP;
                                PID.Ki = KI;
                                PID.Kd = KD;
                                xSemaphoreGive(xMutex);
                                saveConfigToSD();
                                Serial.printf("✅ PID set: KP=%.1f, KI=%.2f, KD=%.1f (saved)\n", KP, KI, KD);
                            }
                        }
                    }
                }
                else if (cmd.startsWith("set ")) {
                    float val = cmd.substring(4).toFloat();
                    if (val >= TEMP_MIN && val <= TEMP_MAX) {
                        if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
                            data.temp_cam_target = val;
                            PID.setpoint = val;
                            xSemaphoreGive(xMutex);
                            saveConfigToSD();
                            Serial.printf("✅ Setpoint set: %.1f°C (saved)\n", val);
                        } else {
                            Serial.println("⚠️ Failed to update setpoint (mutex timeout)");
                        }
                    } else {
                        Serial.printf("❌ Invalid setpoint: %.1f (range: %.1f to %.1f)\n", val, TEMP_MIN, TEMP_MAX);
                    }
                }
                                else if (cmd == "sensors") {
                    Serial.println("\n=== SENSOR VALIDATION STATUS ===");
                    Serial.printf("CAM: Last=%.1f°C, Current=%.1f°C, Invalid=%u, Resets=%u, Error=%s\n",
                                  sensor_cam_val.lastValidTemp, sensor_cam_val.currentTemp,
                                  sensor_cam_val.invalidCount, sensor_cam_val.resetCount,
                                  sensor_cam_val.sensorError ? "YES" : "NO");
                    Serial.printf("TEN: Last=%.1f°C, Current=%.1f°C, Invalid=%u, Resets=%u, Error=%s\n",
                                  sensor_ten_val.lastValidTemp, sensor_ten_val.currentTemp,
                                  sensor_ten_val.invalidCount, sensor_ten_val.resetCount,
                                  sensor_ten_val.sensorError ? "YES" : "NO");
                    Serial.printf("BOX: Last=%.1f°C, Current=%.1f°C, Invalid=%u, Resets=%u, Error=%s\n",
                                  sensor_box_val.lastValidTemp, sensor_box_val.currentTemp,
                                  sensor_box_val.invalidCount, sensor_box_val.resetCount,
                                  sensor_box_val.sensorError ? "YES" : "NO");
                    Serial.printf("AMB: Last=%.1f°C, Current=%.1f°C, Invalid=%u, Resets=%u, Error=%s\n",
                                  sensor_amb_val.lastValidTemp, sensor_amb_val.currentTemp,
                                  sensor_amb_val.invalidCount, sensor_amb_val.resetCount,
                                  sensor_amb_val.sensorError ? "YES" : "NO");
                    Serial.println("==============================\n");
                }
                else if (cmd == "reset_sensors") {
                    Serial.println("\n🔄 Resetting all temperature sensors...");
                    resetTemperatureSensor(&DS_Cam, &sensor_cam, "CAM");
                    resetTemperatureSensor(&DS_Ten, &sensor_ten, "TEN");
                    resetTemperatureSensor(&DS_Box, &sensor_box, "BOX");
                    resetTemperatureSensor(&DS_Amb, &sensor_amb, "AMB");
                    
                    sensor_cam_val.invalidCount = 0;
                    sensor_ten_val.invalidCount = 0;
                    sensor_box_val.invalidCount = 0;
                    sensor_amb_val.invalidCount = 0;
                    
                    sensor_cam_val.sensorError = false;
                    sensor_ten_val.sensorError = false;
                    sensor_box_val.sensorError = false;
                    sensor_amb_val.sensorError = false;
                    
                    Serial.println("✅ All sensors reset successfully\n");
                }
                else if (cmd == "help") {
                    Serial.println("\n=== Available Commands ===");
                    Serial.println("on/off       - Start/stop control");
                    Serial.println("graph        - Enable graph mode (CSV output)");
                    Serial.println("monitor      - Disable graph mode");
                    Serial.println("set X.X      - Set temperature setpoint (-20 to 50)");
                    Serial.println("pid K K K    - Set PID coefficients (KP KI KD)");
                    Serial.println("heap         - Show free heap memory");
                    Serial.println("status       - Show full system status");
                    Serial.println("web_reset    - Restart Ethernet interface");
                    Serial.println("save_config  - Force save config to SD");
                    Serial.println("reset_config - Reset config to defaults");
                    Serial.println("list_files   - List all files on SD card");
                    Serial.println("sensors      - Show sensor validation status");  // 🔧
                    Serial.println("reset_sensors- Reset all temperature sensors");  // 🔧
                    Serial.println("help         - Show this help");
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
    Serial.println("\n=== START PROGRAM v1.14.0 ===");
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
    
    // 🔧 КРИТИЧНО: Создаём мьютекс ПЕРВЫМ
    Serial.println("[MUTEX] Creating mutex...");
    xMutex = xSemaphoreCreateMutex();
    if (xMutex == NULL) {
        Serial.println("❌ FATAL: Mutex creation failed!");
        while(1) {
            Serial.println("⚠️ System halted - no mutex");
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
    Serial.println("✅ Mutex created successfully");
    
    // Загрузка конфигурации
    initConfig();
    
    // Ethernet
    resetEthernetHardware();
    
    // RTC
    Serial.println("Init RTC...");
    if (!rtc1307.begin()) {
        Serial.println("❌ RTC DS1307 not found!");
    } else if (!rtc1307.isrunning()) {
        Serial.println("⚠️ RTC not running — setting time");
        rtc1307.adjust(DateTime(F(__DATE__), F(__TIME__)));
    } else {
        Serial.println("✅ RTC OK");
    }
    
    // Датчики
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

// ==================== LOOP (ПУСТОЙ) ====================
void loop() {
    vTaskDelay(pdMS_TO_TICKS(1000));
}