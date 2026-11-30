#include "web.h"
#include "types.h"
#include "storage.h"
#include "control.h"
#include "rtc_time.h"
#include "mpu9250.h"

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
.btn{display:inline-block;margin:15px 5px;padding:10px 20px;background:#3498db;color:white;border:none;border-radius:5px;font-size:16px;cursor:pointer;text-decoration:none}
.btn:hover{background:#2980b9}
.btn-red{background:#e74c3c}.btn-red:hover{background:#c0392b}
.btn-green{background:#27ae60}.btn-green:hover{background:#219a52}
.btn-blue{background:#3498db}.btn-blue:hover{background:#2980b9}
.btn-orange{background:#f39c12}.btn-orange:hover{background:#d68910}
.btn-purple{background:#9b59b6}.btn-purple:hover{background:#8e44ad}
.status{background:white;padding:15px;border-radius:8px;box-shadow:0 2px 5px rgba(0,0,0,0.1)}
.input-group{margin:20px 0}
.input-group label{display:block;margin-bottom:5px;font-weight:bold}
.input-group input{padding:10px;font-size:18px;width:120px;text-align:center;border:2px solid #3498db;border-radius:5px}
.msg{margin:10px;padding:10px;border-radius:5px;display:none}
.msg-success{background:#d4edda;color:#155724}
.msg-error{background:#f8d7da;color:#721c24}
.msg-info{background:#d1ecf1;color:#0c5460}
.logs-list{background:white;padding:15px;border-radius:8px;box-shadow:0 2px 5px rgba(0,0,0,0.1);max-height:300px;overflow-y:auto;text-align:left}
.log-item{display:flex;align-items:center;padding:8px 0;border-bottom:1px solid #eee}
.log-checkbox{margin-right:10px;width:18px;height:18px}
.log-name{font-family:monospace;font-size:0.95em;flex:1}
.log-size{color:#7f8c8d;font-size:0.85em;margin:0 10px}
.select-all{margin:10px 0}
.pid-section,.mpu-section,.ota-section{background:white;padding:20px;border-radius:8px;box-shadow:0 2px 5px rgba(0,0,0,0.1);margin-top:20px;text-align:left}
.pid-inputs,.mpu-grid{display:flex;gap:15px;justify-content:center;flex-wrap:wrap}
.pid-input,.mpu-value{display:flex;flex-direction:column;align-items:center}
.pid-input input{width:80px;text-align:center}
.mpu-grid{display:grid;grid-template-columns:repeat(3,1fr);gap:15px;margin-top:15px}
.mpu-value{background:#f8f9fa;padding:15px;border-radius:8px;text-align:center}
.mpu-value label{display:block;font-size:0.85em;color:#7f8c8d;margin-bottom:5px}
.mpu-value span{font-size:1.3em;font-weight:bold;color:#2c3e50}
.mpu-status{margin-top:10px;font-size:0.9em}
.mpu-ok{color:#27ae60}.mpu-error{color:#e74c3c}
.mpu-subtitle{font-size:1em;color:#34495e;margin:15px 0 10px;border-bottom:2px solid #3498db;padding-bottom:5px}
.file-config{background:#fff3cd}.file-config .log-name{color:#856404}
.ota-progress{background:#f8f9fa;padding:15px;border-radius:8px;margin:15px 0}
.ota-bar{width:100%;height:25px;background:#e9ecef;border-radius:5px;overflow:hidden;margin:10px 0}
.ota-fill{height:100%;background:linear-gradient(90deg,#27ae60,#2ecc71);width:0%;transition:width 0.3s}
.ota-status{font-weight:bold;margin-top:10px}
.ota-warning{background:#fff3cd;color:#856404;padding:10px;border-radius:5px;margin:10px 0;font-size:0.9em}
</style>
</head><body>
<h2>Термобокс — статус</h2>
<div class="datetime-box"><div class="datetime-time" id="datetime-time">--:--:--</div><div class="datetime-date" id="datetime-date">--.--.----</div></div>
<div class="status"><div id='c'>Уставка: --°C</div><div id='t'>Температура: --°C</div><div id='h'>Нагреватель: --°C</div><div id='a'>Ошибка: --°C</div></div>
<div class="input-group"><label for="setpoint">Уставка температуры (°C):</label><input type="number" id="setpoint" step="0.1" min="-20" max="50" value="5.0"><br><button class="btn btn-green" onclick="setSetpoint()">Сохранить</button></div>
<div class="mpu-section"><h3>📐 Датчик наклона MPU9250</h3>
<div class="mpu-subtitle">📍 Углы (градусы)</div><div class="mpu-grid">
<div class="mpu-value"><label>Angle X</label><span id="mpu_x">--</span></div>
<div class="mpu-value"><label>Angle Y</label><span id="mpu_y">--</span></div>
<div class="mpu-value"><label>Angle Z</label><span id="mpu_z">--</span></div>
</div>
<div class="mpu-subtitle" style="margin-top:15px">🔄 Pitch / Roll</div><div class="mpu-grid">
<div class="mpu-value"><label>Pitch</label><span id="mpu_pitch">--</span></div>
<div class="mpu-value"><label>Roll</label><span id="mpu_roll">--</span></div>
<div class="mpu-value"><label>Status</label><span id="mpu_status" class="mpu-status">--</span></div>
</div>
<div class="mpu-subtitle" style="margin-top:15px">⚡ Ускорение (g)</div><div class="mpu-grid">
<div class="mpu-value"><label>Acc X</label><span id="mpu_acc_x">--</span></div>
<div class="mpu-value"><label>Acc Y</label><span id="mpu_acc_y">--</span></div>
<div class="mpu-value"><label>Acc Z</label><span id="mpu_acc_z">--</span></div>
</div>
<div class="mpu-subtitle" style="margin-top:15px">🌀 Угловая скорость (°/s)</div><div class="mpu-grid">
<div class="mpu-value"><label>Gyro X</label><span id="mpu_gyro_x">--</span></div>
<div class="mpu-value"><label>Gyro Y</label><span id="mpu_gyro_y">--</span></div>
<div class="mpu-value"><label>Gyro Z</label><span id="mpu_gyro_z">--</span></div>
</div>
</div>
<div class="pid-section"><h3>Настройки ПИД-регулятора</h3><div class="pid-inputs">
<div class="pid-input"><label for="pid_kp">Kp:</label><input type="number" id="pid_kp" step="0.1" value="100"></div>
<div class="pid-input"><label for="pid_ki">Ki:</label><input type="number" id="pid_ki" step="0.01" value="0.4"></div>
<div class="pid-input"><label for="pid_kd">Kd:</label><input type="number" id="pid_kd" step="0.1" value="0"></div>
</div><div style="text-align:center;margin-top:15px"><button class="btn btn-blue" onclick="setPID()">Применить коэффициенты</button></div></div>
<div class="ota-section"><h3>🔄 Прошивка через Ethernet</h3>
<div class="ota-warning">⚠️ Внимание! Неправильная прошивка может вывести устройство из строя. Используйте только совместимые .bin файлы!</div>
<div class="input-group">
<label for="firmware">Выберите файл прошивки (.bin):</label>
<input type="file" id="firmware" accept=".bin" style="margin-top:10px">
</div>
<div class="ota-progress" id="otaProgress" style="display:none">
<div>Загрузка прошивки...</div>
<div class="ota-bar"><div class="ota-fill" id="otaFill"></div></div>
<div class="ota-status" id="otaStatus">0%</div>
</div>
<div style="text-align:center;margin-top:15px">
<button class="btn btn-purple" onclick="uploadFirmware()">📤 Загрузить и прошить</button>
<button class="btn btn-blue" onclick="checkOtaStatus()">🔄 Проверить статус</button>
</div>
<div style="margin-top:10px;font-size:0.85em;color:#7f8c8d">
Версия: v2.0.0 | IP: <span id="deviceIp">--</span>
</div>
</div>
<h3>Файлы на SD-карте</h3>
<div class="select-all"><label><input type="checkbox" id="selectAll" onchange="toggleAll(this)"> Выбрать все</label><span id="selectedCount" style="margin-left:15px;color:#7f8c8d">(0 выбрано)</span></div>
<div class="logs-list" id="logsList"><div>Загрузка списка...</div></div>
<div style="margin-top:15px"><button class="btn btn-blue" onclick="loadLogs()">🔄 Обновить список</button><button class="btn btn-orange" onclick="downloadSelected()">⬇️ Скачать выбранные</button><button class="btn btn-red" onclick="deleteSelected()">🗑️ Удалить выбранные</button></div>
<div style="margin-top:30px"><a href='/reset_w5500' class='btn btn-red' onclick="return confirm('Перезагрузить W5500?');">🔄 W5500</a><a href='/reset_esp32' class='btn btn-red' onclick="return confirm('Перезагрузить ESP32?');">🔄 ESP32</a></div>
<script>
let isEditing=false,logFiles=[];
const setpointInput=document.getElementById('setpoint');
setpointInput.addEventListener('focus',()=>{isEditing=true;});
setpointInput.addEventListener('blur',()=>{isEditing=false;});
const u=()=>fetch('/data').then(r=>r.json()).then(d=>{
document.getElementById('c').innerText='Уставка: '+d.c.toFixed(1)+'°C';
document.getElementById('t').innerText='Температура: '+d.t.toFixed(1)+'°C';
document.getElementById('h').innerText='Нагреватель: '+d.h.toFixed(1)+'°C';
document.getElementById('a').innerText='Ошибка: '+(d.a>=0?'+':'')+d.a.toFixed(1)+'°C';
if(!isEditing)setpointInput.value=d.c.toFixed(1);
if(d.x!==undefined)document.getElementById('mpu_x').innerText=d.x.toFixed(2);
if(d.y!==undefined)document.getElementById('mpu_y').innerText=d.y.toFixed(2);
if(d.z!==undefined)document.getElementById('mpu_z').innerText=d.z.toFixed(2);
if(d.pitch!==undefined)document.getElementById('mpu_pitch').innerText=d.pitch.toFixed(2);
if(d.roll!==undefined)document.getElementById('mpu_roll').innerText=d.roll.toFixed(2);
if(d.acc_x!==undefined)document.getElementById('mpu_acc_x').innerText=d.acc_x.toFixed(3);
if(d.acc_y!==undefined)document.getElementById('mpu_acc_y').innerText=d.acc_y.toFixed(3);
if(d.acc_z!==undefined)document.getElementById('mpu_acc_z').innerText=d.acc_z.toFixed(3);
if(d.gyro_x!==undefined)document.getElementById('mpu_gyro_x').innerText=d.gyro_x.toFixed(2);
if(d.gyro_y!==undefined)document.getElementById('mpu_gyro_y').innerText=d.gyro_y.toFixed(2);
if(d.gyro_z!==undefined)document.getElementById('mpu_gyro_z').innerText=d.gyro_z.toFixed(2);
if(d.mpu_ready!==undefined){const s=document.getElementById('mpu_status');s.innerText=d.mpu_ready?'✅ OK':'❌ Error';s.className='mpu-status '+(d.mpu_ready?'mpu-ok':'mpu-error');}
}).catch(()=>document.body.innerHTML='<h2>⚠️ Связь потеряна</h2>');
const loadPID=()=>fetch('/pid').then(r=>r.json()).then(d=>{document.getElementById('pid_kp').value=d.kp;document.getElementById('pid_ki').value=d.ki;document.getElementById('pid_kd').value=d.kd;}).catch(e=>console.log("PID error:",e));
const updateDateTime=()=>fetch('/datetime').then(r=>r.json()).then(d=>{document.getElementById('datetime-time').innerText=d.time;document.getElementById('datetime-date').innerText=d.date;}).catch(e=>console.log("DateTime error:",e));
const setSetpoint=()=>{const val=parseFloat(setpointInput.value);if(isNaN(val)||val<-20||val>50){showMessage('❌ Температура от -20 до 50°C','error');return;}fetch('/setpoint?value='+val).then(r=>r.text()).then(d=>{if(d.includes('OK')){showMessage('✅ Уставка: '+val+'°C','success');isEditing=false;u();}else showMessage('❌ Ошибка','error');}).catch(()=>showMessage('❌ Ошибка связи','error'));};
const setPID=()=>{const kp=parseFloat(document.getElementById('pid_kp').value),ki=parseFloat(document.getElementById('pid_ki').value),kd=parseFloat(document.getElementById('pid_kd').value);if(isNaN(kp)||isNaN(ki)||isNaN(kd)){showMessage('❌ Коэффициенты должны быть числами','error');return;}fetch('/pid?kp='+kp+'&ki='+ki+'&kd='+kd).then(r=>r.text()).then(d=>{if(d.includes('OK'))showMessage('✅ ПИД обновлён','success');else showMessage('❌ Ошибка','error');}).catch(()=>showMessage('❌ Ошибка связи','error'));};
const uploadFirmware=()=>{
const fileInput=document.getElementById('firmware');
const file=fileInput.files[0];
if(!file){showMessage('⚠️ Выберите файл прошивки','error');return;}
if(!file.name.endsWith('.bin')){showMessage('❌ Только .bin файлы','error');return;}
const formData=new FormData();
formData.append('firmware',file);
document.getElementById('otaProgress').style.display='block';
document.getElementById('otaFill').style.width='0%';
document.getElementById('otaStatus').innerText='Загрузка...';
fetch('/firmware',{method:'POST',body:formData})
.then(r=>r.json())
.then(d=>{
if(d.success){
document.getElementById('otaFill').style.width='100%';
document.getElementById('otaStatus').innerText='✅ Прошивка успешна! Перезагрузка...';
showMessage('✅ Прошивка загружена! Устройство перезагрузится.','success');
setTimeout(()=>location.reload(),3000);
}else{
document.getElementById('otaStatus').innerText='❌ Ошибка: '+d.error;
showMessage('❌ Ошибка прошивки: '+d.error,'error');
}
})
.catch(e=>{
document.getElementById('otaStatus').innerText='❌ Ошибка связи';
showMessage('❌ Ошибка связи: '+e,'error');
});
};
const checkOtaStatus=()=>{
fetch('/ota-status').then(r=>r.json()).then(d=>{
if(d.in_progress){
document.getElementById('otaProgress').style.display='block';
document.getElementById('otaFill').style.width=d.progress+'%';
document.getElementById('otaStatus').innerText=d.progress+'%';
}else if(d.success){
showMessage('✅ Прошивка успешна!','success');
}else if(d.error){
showMessage('❌ Ошибка: '+d.error,'error');
}else{
showMessage('ℹ️ OTA не активен','info');
}
}).catch(e=>console.log("OTA status error:",e));
};
const loadLogs=()=>{fetch('/logs').then(r=>r.json()).then(d=>{logFiles=d.files||[];const list=document.getElementById('logsList'),countEl=document.getElementById('selectedCount');if(d.error){list.innerHTML='<div style="color:#e74c3c">❌ Ошибка: '+d.error+'</div>';countEl.innerText='(0 выбрано)';return;}if(logFiles.length===0){list.innerHTML='<div>📭 Нет файлов</div>';countEl.innerText='(0 выбрано)';return;}let html='';logFiles.forEach((f,idx)=>{const sizeKB=(f.size/1024).toFixed(1),isConfig=f.name==='config.json',icon=isConfig?'⚙️':'📄',configClass=isConfig?'file-config:'',canDelete=!isConfig;html+=`<div class="log-item ${configClass}">${canDelete?'<input type="checkbox" class="log-checkbox" data-name="'+f.name+'" onchange="updateCount()">':'<span style="width:18px;margin-right:10px">🔒</span>'}<span class="log-name">${icon} ${f.name}</span><span class="log-size">${sizeKB} KB</span><div class="log-actions"><a href="/download?file=${encodeURIComponent(f.name)}" class="btn btn-blue" style="margin:0;padding:5px 12px;font-size:14px">⬇️</a>${canDelete?'<button class="btn btn-red" style="margin:0;padding:5px 12px;font-size:14px" onclick="deleteFile(\''+f.name+'\')">🗑️</button>':''}</div></div>`;});list.innerHTML=html;updateCount();}).catch(e=>{document.getElementById('logsList').innerHTML='<div style="color:#e74c3c">❌ Ошибка</div>';document.getElementById('selectedCount').innerText='(0 выбрано)';});};
const deleteFile=(name)=>{if(!confirm(`Удалить ${name}?`))return;fetch('/delete?file='+encodeURIComponent(name)).then(r=>r.text()).then(d=>{if(d.includes('OK')){showMessage('✅ Удалён','success');loadLogs();}else showMessage('❌ Ошибка','error');}).catch(()=>showMessage('❌ Ошибка связи','error'));};
const toggleAll=(chk)=>{document.querySelectorAll('.log-checkbox').forEach(cb=>cb.checked=chk.checked);updateCount();};
const updateCount=()=>{document.getElementById('selectedCount').innerText=`(${document.querySelectorAll('.log-checkbox:checked').length} выбрано)`;};
const getSelectedFiles=()=>{const s=[];document.querySelectorAll('.log-checkbox:checked').forEach(cb=>s.push(cb.getAttribute('data-name')));return s;};
const deleteSelected=()=>{const s=getSelectedFiles();if(s.length===0){showMessage('⚠️ Выберите файлы','error');return;}if(!confirm(`Удалить ${s.length} файл(ов)?`))return;showMessage('⏳ Удаление...','success');fetch('/bulk-delete',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({files:s})}).then(r=>r.json()).then(d=>{if(d.deleted>0){showMessage(`✅ Удалено: ${d.deleted}`,'success');loadLogs();}else showMessage('❌ Ошибка','error');}).catch(e=>showMessage('❌ Ошибка связи','error'));};
const downloadSelected=()=>{const s=getSelectedFiles();if(s.length===0){showMessage('⚠️ Выберите файлы','error');return;}showMessage(`⏳ Скачивание ${s.length} файл(ов)...`,'success');s.forEach((name,idx)=>setTimeout(()=>window.open(`/download?file=${encodeURIComponent(name)}`,'_blank'),idx*500));};
const showMessage=(text,type)=>{const msg=document.getElementById('msg');msg.innerText=text;msg.className='msg msg-'+type;msg.style.display='block';setTimeout(()=>msg.style.display='none',3000);};
u();updateDateTime();loadPID();loadLogs();setInterval(u,2000);setInterval(updateDateTime,500);setInterval(loadLogs,30000);
</script>
</body></html>
)rawliteral";

void sendProgmem(EthernetClient &client, const char *pgmStr) {
    char buffer[64];
    uint16_t i = 0;
    char c;
    while ((c = pgm_read_byte(pgmStr++)) != 0) {
        buffer[i++] = c;
        if (i == sizeof(buffer) - 1) { buffer[i] = '\0'; client.print(buffer); i = 0; }
    }
    if (i > 0) { buffer[i] = '\0'; client.print(buffer); }
}

void handleResetW5500(EthernetClient &client) {
    client.println("HTTP/1.1 200 OK");client.println("Content-Type: text/plain; charset=utf-8");client.println("Connection: close");client.println("Content-Length: 22");client.println();client.println("Перезагрузка W5500...");client.stop();delay(2000);resetEthernetHardware();
}

void handleResetESP32(EthernetClient &client) {
    client.println("HTTP/1.1 200 OK");client.println("Content-Type: text/plain; charset=utf-8");client.println("Connection: close");client.println("Content-Length: 25");client.println();client.println("ESP32 перезагрузка...");client.stop();delay(2000);ESP.restart();
}

void handleSetpoint(EthernetClient &client, String request) {
    if (xMutex == NULL) { client.println("HTTP/1.1 503 Service Unavailable");client.println("Content-Type: text/plain");client.println("Connection: close");client.println("Content-Length: 25");client.println();client.print("ERROR: System busy");return; }
    float newValue = 0; bool valid = false;
    int valuePos = request.indexOf("value=");
    if (valuePos >= 0) { String valueStr = request.substring(valuePos + 6); int endPos = valueStr.indexOf(' '); if (endPos >= 0) valueStr = valueStr.substring(0, endPos); endPos = valueStr.indexOf('&'); if (endPos >= 0) valueStr = valueStr.substring(0, endPos); endPos = valueStr.indexOf('\r'); if (endPos >= 0) valueStr = valueStr.substring(0, endPos); newValue = valueStr.toFloat(); if (newValue >= TEMP_MIN && newValue <= TEMP_MAX) valid = true; }
    if (valid && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
        data.temp_cam_target = newValue; PID.setpoint = newValue; xSemaphoreGive(xMutex); saveConfigToSD();
        Serial.printf("[WEB] ✅ Setpoint updated: %.1f°C (saved)\n", newValue);
        String response = "OK: " + String(newValue, 1);
        client.println("HTTP/1.1 200 OK");client.println("Content-Type: text/plain; charset=utf-8");client.println("Connection: close");client.print("Content-Length: ");client.println(response.length());client.println();client.print(response);
    } else { String response = "ERROR: Invalid value"; client.println("HTTP/1.1 400 Bad Request");client.println("Content-Type: text/plain; charset=utf-8");client.println("Connection: close");client.print("Content-Length: ");client.println(response.length());client.println();client.print(response); }
}

void handlePID(EthernetClient &client, String request) {
    if (xMutex == NULL) { client.println("HTTP/1.1 503 Service Unavailable");client.println("Content-Type: text/plain");client.println("Connection: close");client.println("Content-Length: 25");client.println();client.print("ERROR: System busy");return; }
    if (request.indexOf("kp=") >= 0) {
        float newKP = 0, newKI = 0, newKD = 0;
        int kpPos = request.indexOf("kp="), kiPos = request.indexOf("ki="), kdPos = request.indexOf("kd=");
        if (kpPos >= 0) { String val = request.substring(kpPos + 3); int endPos = val.indexOf('&'); if (endPos >= 0) val = val.substring(0, endPos); newKP = val.toFloat(); }
        if (kiPos >= 0) { String val = request.substring(kiPos + 3); int endPos = val.indexOf('&'); if (endPos >= 0) val = val.substring(0, endPos); newKI = val.toFloat(); }
        if (kdPos >= 0) { String val = request.substring(kdPos + 3); int endPos = val.indexOf('&'); if (endPos >= 0) val = val.substring(0, endPos); newKD = val.toFloat(); }
        if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
            KP = newKP; KI = newKI; KD = newKD; PID.Kp = KP; PID.Ki = KI; PID.Kd = KD; xSemaphoreGive(xMutex); saveConfigToSD();
            Serial.printf("[WEB] ✅ PID updated: KP=%.1f, KI=%.2f, KD=%.1f\n", KP, KI, KD);
            String response = "OK"; client.println("HTTP/1.1 200 OK");client.println("Content-Type: text/plain; charset=utf-8");client.println("Connection: close");client.print("Content-Length: ");client.println(response.length());client.println();client.print(response);
        } else { String response = "ERROR: Mutex timeout"; client.println("HTTP/1.1 500 Internal Server Error");client.println("Content-Type: text/plain; charset=utf-8");client.println("Connection: close");client.print("Content-Length: ");client.println(response.length());client.println();client.print(response); }
    } else {
        float cKP = 0, cKI = 0, cKD = 0;
        if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) { cKP = KP; cKI = KI; cKD = KD; xSemaphoreGive(xMutex); }
        char json[64]; int len = snprintf(json, sizeof(json), "{\"kp\":%.1f,\"ki\":%.2f,\"kd\":%.1f}", cKP, cKI, cKD);
        client.println("HTTP/1.1 200 OK");client.println("Content-Type: application/json; charset=utf-8");client.println("Connection: close");client.print("Content-Length: ");client.println(len);client.println();client.print(json);
    }
}

void handleData(EthernetClient &client) {
    if (xMutex == NULL) { client.println("HTTP/1.1 503 Service Unavailable");client.println("Content-Type: text/plain");client.println("Connection: close");client.println("Content-Length: 25");client.println();client.print("ERROR: System busy");return; }
    float c = 0, t = 0, h = 0, a = 0, x = 0, y = 0, z = 0, pitch = 0, roll = 0, acc_x = 0, acc_y = 0, acc_z = 0, gyro_x = 0, gyro_y = 0, gyro_z = 0;
    bool mpuReady = false;
    if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
        c = data.temp_cam_target; t = data.temp_cam_current; h = data.temp_ten_current; a = data.temp_cam_error;
        x = data.angle_x; y = data.angle_y; z = data.angle_z; pitch = data.pitch; roll = data.roll;
        acc_x = data.acc_x; acc_y = data.acc_y; acc_z = data.acc_z;
        gyro_x = data.gyro_x; gyro_y = data.gyro_y; gyro_z = data.gyro_z;
        mpuReady = flag_mpu;
        xSemaphoreGive(xMutex);
    }
    char json[512];
    int len = snprintf(json, sizeof(json), "{\"c\":%.1f,\"t\":%.1f,\"h\":%.1f,\"a\":%.1f,\"x\":%.2f,\"y\":%.2f,\"z\":%.2f,\"pitch\":%.2f,\"roll\":%.2f,\"acc_x\":%.3f,\"acc_y\":%.3f,\"acc_z\":%.3f,\"gyro_x\":%.2f,\"gyro_y\":%.2f,\"gyro_z\":%.2f,\"mpu_ready\":%s}", c, t, h, a, x, y, z, pitch, roll, acc_x, acc_y, acc_z, gyro_x, gyro_y, gyro_z, mpuReady ? "true" : "false");
    client.println("HTTP/1.1 200 OK");client.println("Content-Type: application/json; charset=utf-8");client.println("Connection: close");client.print("Content-Length: ");client.println(len);client.println();client.print(json);
}

void handleDateTime(EthernetClient &client) {
    String timeStr = get_time(); String dateStr = get_date();
    char json[64]; int len = snprintf(json, sizeof(json), "{\"time\":\"%s\",\"date\":\"%s\"}", timeStr.c_str(), dateStr.c_str());
    client.println("HTTP/1.1 200 OK");client.println("Content-Type: application/json; charset=utf-8");client.println("Connection: close");client.print("Content-Length: ");client.println(len);client.println();client.print(json);
}

// 🔧 OTA: Загрузка прошивки
void handleFirmwareUpload(EthernetClient &client) {
    Serial.println("[OTA] Firmware upload started");
    
    // Пропускаем заголовки HTTP
    String line;
    int contentLength = 0;
    bool isBody = false;
    unsigned long startTime = millis();
    
    while (millis() - startTime < 5000) {
        line = client.readStringUntil('\n');
        line.trim();
        if (line.startsWith("Content-Length:")) {
            contentLength = line.substring(15).toInt();
        }
        if (line == "") {
            isBody = true;
            break;
        }
    }
    
    if (contentLength <= 0 || contentLength > OTA_MAX_SIZE) {
        Serial.printf("[OTA] ❌ Invalid content length: %d\n", contentLength);
        client.println("HTTP/1.1 400 Bad Request");
        client.println("Content-Type: application/json");
        client.println("Connection: close");
        client.println();
        client.print("{\"success\":false,\"error\":\"Invalid file size\"}");
        return;
    }
    
    // Начинаем обновление
    if (!Update.begin(OTA_MAX_SIZE)) {
        Serial.printf("[OTA] ❌ Update.begin failed: %s\n", Update.errorString());
        client.println("HTTP/1.1 500 Internal Server Error");
        client.println("Content-Type: application/json");
        client.println("Connection: close");
        client.println();
        client.print("{\"success\":false,\"error\":\"Update init failed\"}");
        return;
    }
    
    otaInProgress = true;
    otaProgress = 0;
    otaTotalSize = contentLength;
    otaSuccess = false;
    
    // Читаем и записываем прошивку
    size_t written = 0;
    uint8_t buffer[512];
    unsigned long readStart = millis();
    
    while (written < contentLength && millis() - readStart < 30000) {
        size_t toRead = contentLength - written;
        if (toRead > sizeof(buffer)) toRead = sizeof(buffer);
        
        size_t read = client.read(buffer, toRead);
        if (read > 0) {
            size_t wrote = Update.write(buffer, read);
            if (wrote != read) {
                Serial.printf("[OTA] ❌ Write mismatch: %d vs %d\n", wrote, read);
                break;
            }
            written += wrote;
            otaProgress = (written * 100) / contentLength;
            Serial.printf("[OTA] Progress: %u%% (%u/%u)\n", otaProgress, written, contentLength);
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    
    // Завершаем обновление
    if (Update.end(true)) {
        otaSuccess = true;
        Serial.println("[OTA] ✅ Firmware update successful!");
        client.println("HTTP/1.1 200 OK");
        client.println("Content-Type: application/json");
        client.println("Connection: close");
        client.println();
        client.print("{\"success\":true,\"message\":\"Update successful. Rebooting...\"}");
        client.stop();
        delay(2000);
        ESP.restart();
    } else {
        Serial.printf("[OTA] ❌ Update.end failed: %s\n", Update.errorString());
        client.println("HTTP/1.1 500 Internal Server Error");
        client.println("Content-Type: application/json");
        client.println("Connection: close");
        client.println();
        client.print("{\"success\":false,\"error\":\"Update failed: " + String(Update.errorString()) + "\"}");
    }
    
    otaInProgress = false;
}

// 🔧 OTA: Статус обновления
void handleFirmwareStatus(EthernetClient &client) {
    char json[128];
    int len;
    if (otaInProgress) {
        len = snprintf(json, sizeof(json), "{\"in_progress\":true,\"progress\":%lu,\"total\":%lu}", otaProgress, otaTotalSize);
    } else if (otaSuccess) {
        len = snprintf(json, sizeof(json), "{\"success\":true,\"message\":\"Update completed\"}");
    } else {
        len = snprintf(json, sizeof(json), "{\"in_progress\":false,\"message\":\"No update in progress\"}");
    }
    client.println("HTTP/1.1 200 OK");
    client.println("Content-Type: application/json");
    client.println("Connection: close");
    client.print("Content-Length: ");
    client.println(len);
    client.println();
    client.print(json);
}

void handleRoot(EthernetClient &client) {
    size_t len = 0; while (pgm_read_byte(&INDEX_HTML[len]) != 0) len++;
    client.println("HTTP/1.1 200 OK");client.println("Content-Type: text/html; charset=utf-8");client.println("Connection: close");client.print("Content-Length: ");client.println(len);client.println();sendProgmem(client, INDEX_HTML);
}

void handleRequest(EthernetClient &client) {
    client.setTimeout(WEB_TIMEOUT_MS);
    String request = client.readStringUntil('\n'); request.trim();
    if (request.length() == 0) return;
    webRequestCount++;
    Serial.printf("[WEB] Request: '%s' (Heap: %u)\n", request.c_str(), esp_get_free_heap_size());
    if (request.startsWith("GET /reset_w5500")) handleResetW5500(client);
    else if (request.startsWith("GET /reset_esp32")) handleResetESP32(client);
    else if (request.startsWith("GET /setpoint")) handleSetpoint(client, request);
    else if (request.startsWith("GET /pid")) handlePID(client, request);
    else if (request.startsWith("GET /logs")) handleLogsList(client);
    else if (request.startsWith("GET /download")) handleFileDownload(client, request);
    else if (request.startsWith("GET /delete")) handleFileDelete(client, request);
    else if (request.startsWith("POST /bulk-delete")) handleBulkDelete(client);
    else if (request.startsWith("GET /data")) handleData(client);
    else if (request.startsWith("GET /datetime")) handleDateTime(client);
    else if (request.startsWith("GET /ota-status")) handleFirmwareStatus(client);
    else if (request.startsWith("POST /firmware")) handleFirmwareUpload(client);
    else if (request.startsWith("GET /") || request.startsWith("GET /?")) handleRoot(client);
    else { client.println("HTTP/1.1 404 Not Found");client.println("Content-Type: text/plain");client.println("Connection: close");client.println();client.println("404 Not Found"); }
}

void resetEthernetHardware() {
    Serial.println("[ETH] Hardware reset W5500...");
    #if defined(W5500_RST)
    pinMode(W5500_RST, OUTPUT); digitalWrite(W5500_RST, LOW); delay(200); digitalWrite(W5500_RST, HIGH); delay(500);
    #endif
    digitalWrite(SD_CS, HIGH); delayMicroseconds(10);
    Ethernet.init(W5500_CS); Ethernet.begin(mac, ip, dns, gateway); delay(500);
    server.begin();
    Serial.print("[ETH] New IP: "); Serial.println(Ethernet.localIP());
    webErrorCount = 0;
}

void checkEthernetHealth() {
    IPAddress localIP = Ethernet.localIP();
    if (localIP[0] == 0) { Serial.println("[ETH] ❌ Link lost! Attempting recovery..."); webErrorCount++; if (webErrorCount > 3) resetEthernetHardware(); }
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