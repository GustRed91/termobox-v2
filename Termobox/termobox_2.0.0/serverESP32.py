import requests
from flask import Flask, Response, request, jsonify
#import stream

# ================= КОНФИГУРАЦИЯ =================
# IP-адрес ESP32 (должен совпадать с тем, что в скетче)
ESP32_IP = "192.168.10.121"
ESP32_PORT = 80
ESP32_BASE_URL = f"http://{ESP32_IP}:{ESP32_PORT}"

app = Flask(__name__)

# ================= HTML ИНТЕРФЕЙС =================
# Тот же HTML, что был в ESP32, но теперь хранится здесь
INDEX_HTML = """
<!DOCTYPE html><html><head>
<meta charset='utf-8'>
<title>Термобокс ESP32 (Remote)</title>
<meta name="viewport" content="width=device-width, initial-scale=1">
<style>
body{font-family:sans-serif;text-align:center;margin:15px;background:#f5f7fa}
h2{color:#2c3e50;margin-bottom:5px}
h3{color:#34495e;margin:20px 0 10px}
div{font-size:1.2em;margin:8px 0}
#t{color:#e74c3c;font-weight:bold}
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
</style>
</head><body>
<h2>🌡️ Термобокс — статус (PC Server)</h2>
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
<h3>📁 Логи на SD-карте</h3>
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
}).catch(()=>document.body.innerHTML='<h2>⚠️ Связь с сервером потеряна</h2>');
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
list.innerHTML='<div>📭 Нет файлов логов</div>';
countEl.innerText='(0 выбрано)';
return;
}
let html='';
logFiles.forEach((f, idx)=>{
const sizeKB=(f.size/1024).toFixed(1);
const dateStr=f.name.match(/^(\\d{2}\\d{2}\\d{4})/)?.[1]||'?';
html+=`<div class="log-item">
<input type="checkbox" class="log-checkbox" data-name="${f.name}" onchange="updateCount()">
<span class="log-name">📄 ${f.name}</span>
<span class="log-size">${sizeKB} KB (${dateStr})</span>
<div class="log-actions">
<a href="/download?file=${encodeURIComponent(f.name)}" class="btn btn-blue" style="margin:0;padding:5px 12px;font-size:14px">⬇️</a>
</div>
</div>`;
});
list.innerHTML=html;
updateCount();
})
.catch(e=>{
document.getElementById('logsList').innerHTML='<div style="color:#e74c3c">❌ Ошибка загрузки списка</div>';
document.getElementById('selectedCount').innerText='(0 выбрано)';
});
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
if(!confirm(`Удалить ${selected.length} файл(ов)? Это действие нельзя отменить!`)){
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
loadLogs();
setInterval(u,2000);
setInterval(loadLogs,30000);
</script>
</body></html>
"""

# ================= ПРОКСИ ФУНКЦИИ =================

def proxy_get(endpoint):
    """Отправляет GET запрос на ESP32 и возвращает ответ"""
    try:
        resp = requests.get(f"{ESP32_BASE_URL}{endpoint}", timeout=5)
        return Response(resp.content, status=resp.status_code, content_type=resp.headers.get('Content-Type'))
    except requests.exceptions.RequestException as e:
        return Response(f"Error connecting to ESP32: {str(e)}", status=503, content_type="text/plain")

def proxy_post(endpoint, json_data=None):
    """Отправляет POST запрос на ESP32 и возвращает ответ"""
    try:
        resp = requests.post(f"{ESP32_BASE_URL}{endpoint}", json=json_data, timeout=10)
        return Response(resp.content, status=resp.status_code, content_type=resp.headers.get('Content-Type'))
    except requests.exceptions.RequestException as e:
        return Response(f"Error connecting to ESP32: {str(e)}", status=503, content_type="text/plain")

# ================= МАРШРУТЫ FLASK =================

@app.route('/')
def index():
    """Отдает HTML интерфейс"""
    return INDEX_HTML

@app.route('/data')
def get_data():
    """Прокси для данных датчиков"""
    return proxy_get('/data')

@app.route('/setpoint')
def set_setpoint():
    """Прокси для установки уставки"""
    # Передаем query параметры напрямую
    return proxy_get(f'/setpoint?{request.query_string.decode()}')

@app.route('/logs')
def get_logs():
    """Прокси для списка логов"""
    return proxy_get('/logs')

@app.route('/download')
def download_file():
    """Прокси для скачивания файла (Streaming)"""
    try:
        # Запрос к ESP32 с stream=True чтобы не грузить память ПК
        esp_resp = requests.get(f"{ESP32_BASE_URL}/download?{request.query_string.decode()}", stream=True, timeout=30)
        if esp_resp.status_code != 200:
            return Response("File not found on ESP32", status=404)
        
        # Создаем ответ для браузера с заголовками от ESP32
        response = Response(esp_resp.iter_content(chunk_size=4096), status=200)
        response.headers['Content-Disposition'] = esp_resp.headers.get('Content-Disposition')
        response.headers['Content-Type'] = esp_resp.headers.get('Content-Type')
        response.headers['Content-Length'] = esp_resp.headers.get('Content-Length')
        return response
    except Exception as e:
        return Response(f"Download error: {str(e)}", status=500)

@app.route('/bulk-delete', methods=['POST'])
def bulk_delete():
    """Прокси для массового удаления"""
    try:
        data = request.get_json()
        return proxy_post('/bulk-delete', json_data=data)
    except Exception as e:
        return Response(f"Error: {str(e)}", status=500)

@app.route('/reset_esp32')
def reset_esp32():
    return proxy_get('/reset_esp32')

@app.route('/reset_w5500')
def reset_w5500():
    return proxy_get('/reset_w5500')

if __name__ == '__main__':
    print(f"Starting Server on http://127.0.0.1:5000")
    print(f"Forwarding API requests to ESP32 at {ESP32_BASE_URL}")
    # threaded=True важен для обработки нескольких запросов одновременно
    app.run(host='0.0.0.0', port=5000, debug=False, threaded=True)