#include "web.h"
#include "types.h"
#include "storage.h"
#include "control.h"
#include "rtc_time.h"
#include "protection.h"
#include "camera.h"
#include "sensors.h"
#include "ota.h"

/**
 * Отправляет строку из PROGMEM клиенту.
 */
void sendProgmem(EthernetClient& client, const char* pgmStr) {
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

static void sendResponse(EthernetClient& client, const char* status, const char* type, const String& body) {
    client.print("HTTP/1.1 "); client.println(status);
    client.print("Content-Type: "); client.print(type); client.println("; charset=utf-8");
    client.println("Connection: close");
    client.print("Content-Length: ");
    client.println(body.length());
    client.println();
    client.print(body);
}

static void sendText(EthernetClient& client, int code, const String& body, const char* type = "text/plain") {
    if (code == 200) sendResponse(client, "200 OK", type, body);
    else if (code == 400) sendResponse(client, "400 Bad Request", type, body);
    else if (code == 401) sendResponse(client, "401 Unauthorized", type, body);
    else if (code == 404) sendResponse(client, "404 Not Found", type, body);
    else sendResponse(client, "500 Internal Server Error", type, body);
}

/**
 * Значение параметра key из строки "GET /path?a=1&b=2 HTTP/1.1".
 */
static bool getParam(const String& request, const char* key, String& value) {
    String pattern = String(key) + "=";
    int pos = -1;
    int from = 0;
    while ((pos = request.indexOf(pattern, from)) >= 0) {
        char before = pos > 0 ? request.charAt(pos - 1) : ' ';
        if (before == '?' || before == '&') break;
        from = pos + 1;
    }
    if (pos < 0) return false;
    int start = pos + pattern.length();
    int end = start;
    while (end < (int)request.length()) {
        char c = request.charAt(end);
        if (c == '&' || c == ' ' || c == '\r' || c == '\n') break;
        end++;
    }
    value = request.substring(start, end);
    value.replace("%20", " ");
    value.replace("%3A", ":");
    value.replace("%3a", ":");
    value.replace("+", " ");
    value.replace("%22", "");
    value.replace("\"", "");
    return true;
}

void handleResetW5500(EthernetClient& client) {
    sendResponse(client, "200 OK", "text/plain", "Перезагрузка W5500...");
    client.stop();
    delay(2000);
    resetEthernetHardware();
}

void handleResetESP32(EthernetClient& client) {
    sendResponse(client, "200 OK", "text/plain", "ESP32 перезагрузка...");
    client.stop();
    delay(2000);
    ESP.restart();
}

void handleSetpoint(EthernetClient& client, String request) {
    String valueStr;
    if (!getParam(request, "value", valueStr)) {
        sendText(client, 400, "ERROR: нужен параметр value");
        return;
    }
    float newValue = valueStr.toFloat();
    if (newValue < TEMP_MIN || newValue > TEMP_MAX) {
        sendText(client, 400, "ERROR: уставка вне диапазона " + String(TEMP_MIN, 0) + ".." + String(TEMP_MAX, 0));
        return;
    }
    data.temp_cam_target = newValue;
    PID.setpoint = newValue;
    saveSettings();
    Serial.printf("[WEB] Уставка: %.1f C\n", newValue);
    sendText(client, 200, "OK: " + String(newValue, 1));
}

void handlePID(EthernetClient& client, String request) {
    String v;
    if (getParam(request, "kp", v)) {
        KP = v.toFloat();
        if (getParam(request, "ki", v)) KI = v.toFloat();
        if (getParam(request, "kd", v)) KD = v.toFloat();
        PID.Kp = KP; PID.Ki = KI; PID.Kd = KD;
        saveSettings();
        Serial.printf("[WEB] ПИД: KP=%.1f KI=%.2f KD=%.1f\n", KP, KI, KD);
        sendText(client, 200, "OK");
    } else {
        char json[64];
        snprintf(json, sizeof(json), "{\"kp\":%.1f,\"ki\":%.2f,\"kd\":%.1f}", KP, KI, KD);
        sendText(client, 200, json, "application/json");
    }
}

/**
 * /data — совместимый со старым логгером набор полей плюс новые.
 */
void handleData(EthernetClient& client) {
    String j = "{";
    char b[384];
    snprintf(b, sizeof(b),
             "\"c\":%.2f,\"t\":%.2f,\"h\":%.2f,\"a\":%.2f,\"amb\":%.2f,\"box\":%.2f,"
             "\"pid\":%.1f,\"pwm\":%d,\"ten_state\":\"%s\",\"ten_avg\":%.2f,\"ten_avg_n\":%u,"
             "\"pusk\":%d,\"box_id\":%d,\"fw\":\"%s\",\"uptime\":%lu,",
             data.temp_cam_target, data.temp_cam_current, data.temp_ten_current, data.temp_cam_error,
             data.temp_amb_current, data.temp_box_current, data.pid_output, (int)data.pwm_output,
             tenStateName(data.ten_state), tenAverage(), tenAverageSamples(),
             (int)pusk, BOX_ID, FIRMWARE_VERSION, currentTime / 1000);
    j += b;
    j += camStatusJson();
    j += "}";
    sendText(client, 200, j, "application/json");
}

void handleTen(EthernetClient& client, String request) {
    TenConfig cfg = tenCfg;
    bool changed = false;
    String v;
    if (getParam(request, "warn", v)) { cfg.warn = v.toFloat(); changed = true; }
    if (getParam(request, "off", v))  { cfg.off = v.toFloat(); changed = true; }
    if (getParam(request, "hyst", v)) { cfg.hyst = v.toFloat(); changed = true; }
    if (getParam(request, "avg", v))  { cfg.avg_limit = v.toFloat(); changed = true; }
    if (getParam(request, "n", v))    { cfg.avg_count = (uint16_t)v.toInt(); changed = true; }
    if (getParam(request, "default", v)) { tenResetConfig(); cfg = tenCfg; changed = false; }

    if (changed) {
        String err;
        if (!tenValidateConfig(cfg, err)) {
            sendText(client, 400, "{\"error\":\"" + err + "\"}", "application/json");
            return;
        }
        tenCfg = cfg;
        tenSaveConfig();
        Serial.printf("[WEB] ТЭН: warn=%.1f off=%.1f hyst=%.1f avg=%.1f n=%u\n",
                      tenCfg.warn, tenCfg.off, tenCfg.hyst, tenCfg.avg_limit, tenCfg.avg_count);
    }
    char json[256];
    snprintf(json, sizeof(json),
             "{\"warn\":%.1f,\"off\":%.1f,\"hyst\":%.1f,\"avg\":%.1f,\"n\":%u,\"n_max\":%d,"
             "\"state\":\"%s\",\"ten_avg\":%.2f,\"ten_avg_n\":%u}",
             tenCfg.warn, tenCfg.off, tenCfg.hyst, tenCfg.avg_limit, tenCfg.avg_count, TEN_AVG_COUNT_MAX,
             tenStateName(tenState()), tenAverage(), tenAverageSamples());
    sendText(client, 200, json, "application/json");
}

/**
 * /camera — состояние, ручное вкл/выкл, авто, перезагрузка, пороги.
 */
void handleCamera(EthernetClient& client, String request) {
    String v;
    if (getParam(request, "on", v)) {
        bool on = (v == "1");
        String msg, warn;
        if (on) camManualOn(msg, warn); else camManualOff(msg);
        String body = "OK: " + msg;
        if (warn.length()) body += "; ВНИМАНИЕ: " + warn;
        sendText(client, 200, body);
        return;
    }
    if (getParam(request, "auto", v)) {
        camAuto();
        sendText(client, 200, "OK: авто");
        return;
    }
    if (getParam(request, "reboot", v)) {
        if (getParam(request, "ms", v)) {
            String err;
            camSetParam("reboot", v.toFloat(), err);
        }
        sendText(client, 200, "OK: " + camReboot());
        return;
    }
    if (getParam(request, "default", v)) {
        camResetConfig();
        sendText(client, 200, "{" + camStatusJson() + "}", "application/json");
        return;
    }
    bool changed = false;
    const char* names[] = {"tmin", "tmax", "tmaxr", "boxmin", "boxr", "band", "hold", "reboot", "timeout"};
    for (const char* n : names) {
        if (getParam(request, n, v)) {
            String err;
            if (!camSetParam(n, v.toFloat(), err)) {
                sendText(client, 400, "{\"error\":\"" + err + "\"}", "application/json");
                return;
            }
            changed = true;
        }
    }
    if (changed) Serial.println("[WEB] Настройки камеры обновлены");
    sendText(client, 200, "{" + camStatusJson() + "}", "application/json");
}

static void handleSensorsPage(EthernetClient& client) {
    static const char PAGE[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Датчики термобокса</title>
<style>body{font-family:sans-serif;max-width:640px;margin:24px auto;padding:0 16px}
select,button{font-size:16px;padding:8px;margin:4px 0;width:100%;box-sizing:border-box}
table{width:100%;border-collapse:collapse}td,th{border:1px solid #999;padding:4px;font-size:14px}
#msg{margin-top:12px;white-space:pre-wrap}</style></head><body>
<h2>Датчики на шине 1-Wire</h2>
<table id="t"><tr><th>Адрес</th><th>T, °C</th><th>Роль</th></tr></table>
<p>Назначение ролей (сохраняется в памяти платы):</p>
<div id="roles"></div>
<button id="save">Сохранить</button>
<button id="reset">Сбросить к адресам из прошивки</button>
<div id="msg"></div>
<script>
var R=[['ten','ТЭН'],['amb','Окружающая'],['cam','Объектив'],['box','Корпус']];
var found=[];
function opts(sel){var h='<option value="">— не назначен —</option>';
 for(var i=0;i<found.length;i++){var f=found[i];h+='<option value="'+f.a+'"'+(f.a==sel?' selected':'')+'>'+f.a+' ('+f.t+' °C)</option>';}return h;}
function render(j){found=[];var rows='';
 for(var i=0;i<j.count;i++){var a=j['a'+i];if(!a)continue;var t=j['t'+i];var r=j['r'+i]||'';found.push({a:a,t:t});
  rows+='<tr><td>'+a+'</td><td>'+t+'</td><td>'+(r||'—')+'</td></tr>';}
 t.innerHTML='<tr><th>Адрес</th><th>T, °C</th><th>Роль</th></tr>'+rows;
 var h='';for(var k=0;k<R.length;k++){var key=R[k][0];h+='<p>'+R[k][1]+':<br><select id="s_'+key+'">'+opts(j[key]||'')+'</select></p>';}
 roles.innerHTML=h;}
function load(){fetch('/sensors?format=json').then(r=>r.json()).then(render).catch(e=>msg.textContent='Ошибка: '+e);}
save.onclick=function(){var ps=[];for(var k=0;k<R.length;k++){var key=R[k][0];var el=document.getElementById('s_'+key);
 ps.push(fetch('/sensors?set='+key+'&addr='+encodeURIComponent(el.value)).then(r=>r.text()).then(t=>key+': '+t));}
 Promise.all(ps).then(a=>{msg.textContent=a.join('\n');load();});};
reset.onclick=function(){fetch('/sensors?reset=1').then(r=>r.text()).then(t=>{msg.textContent=t;load();});};
load();
</script></body></html>
)HTML";
    client.println("HTTP/1.1 200 OK");
    client.println("Content-Type: text/html; charset=utf-8");
    client.println("Connection: close");
    client.print("Content-Length: ");
    client.println(strlen_P(PAGE));
    client.println();
    sendProgmem(client, PAGE);
}

static void handleSensors(EthernetClient& client, String request) {
    String v;
    if (getParam(request, "set", v)) {
        String role = v, addr, err;
        getParam(request, "addr", addr);
        if (sensorSetRole(role, addr, err)) {
            sendText(client, 200, "OK: " + role + " = " + addr);
        } else {
            sendText(client, 400, "ERROR: " + err);
        }
        return;
    }
    if (getParam(request, "clear", v)) {
        String err;
        if (sensorClearRole(v, err)) sendText(client, 200, "OK: " + v + " снят");
        else sendText(client, 400, "ERROR: " + err);
        return;
    }
    if (getParam(request, "reset", v)) {
        sensorResetRoles();
        sendText(client, 200, "OK: адреса из прошивки");
        return;
    }
    if (getParam(request, "format", v) && v == "json") {
        sendText(client, 200, sensorsJson(), "application/json");
        return;
    }
    handleSensorsPage(client);
}

void handleStatus(EthernetClient& client) {
    sendText(client, 200, statusJson(), "application/json");
}

String statusJson() {
    String j = "{";
    char b[320];
    snprintf(b, sizeof(b),
             "\"c\":%.2f,\"t\":%.2f,\"h\":%.2f,\"a\":%.2f,\"tb\":%.2f,\"ta\":%.2f,"
             "\"pid\":%.1f,\"pwm\":%d,\"kp\":%.2f,\"ki\":%.3f,\"kd\":%.2f,\"on\":%d,"
             "\"fault\":%lu,\"ten_avg\":%.2f,\"ten_state\":\"%s\",",
             data.temp_cam_target, data.temp_cam_current, data.temp_ten_current, data.temp_cam_error,
             data.temp_box_current, data.temp_amb_current, data.pid_output, (int)data.pwm_output,
             KP, KI, KD, pusk ? 1 : 0, (unsigned long)sensorFaultCount, tenAverage(),
             tenStateName(data.ten_state));
    j += b;
    j += camStatusJson();
    char macStr[18];
    snprintf(macStr, sizeof(macStr), "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    j += ",\"date\":\"" + get_date() + "\",\"time\":\"" + get_time() + "\"";
    j += ",\"up\":" + String(millis() / 1000);
    j += ",\"ip\":\"" + Ethernet.localIP().toString() + "\"";
    j += ",\"gw\":\"" + gateway.toString() + "\"";
    j += ",\"mask\":\"" + subnet.toString() + "\"";
    j += ",\"req\":" + String(webRequestCount);
    j += ",\"heap\":" + String(esp_get_free_heap_size());
    j += ",\"mac\":\"" + String(macStr) + "\"";
    j += ",\"fw\":\"" FIRMWARE_VERSION "\",\"box_id\":" + String(BOX_ID) + "}";
    return j;
}

void handleControl(EthernetClient& client, String request) {
    String v;
    if (!getParam(request, "on", v) || (v != "0" && v != "1")) {
        sendText(client, 400, "ERR: on=0|1");
        return;
    }
    applyPusk(v == "1");
    saveSettings();
    Serial.printf("[WEB] Управление: %s\n", pusk ? "ВКЛ" : "ВЫКЛ");
    sendText(client, 200, pusk ? "OK: on" : "OK: off");
}

void handleSetTime(EthernetClient& client, String request) {
    String v;
    if (getParam(request, "dt", v)) v.replace("T", " ");  // поддержать формат ISO из логера
    if (v.length() && set_datetime(v)) {
        Serial.printf("[WEB] Часы: %s %s\n", get_date().c_str(), get_time().c_str());
        sendText(client, 200, "OK: " + get_date() + " " + get_time());
    } else {
        sendText(client, 400, "ERROR: dt=ГГГГ-ММ-ДДTЧЧ:ММ:СС");
    }
}

void handleNetwork(EthernetClient& client, String request) {
    String v;
    if (getParam(request, "default", v)) {
        Preferences p;
        p.begin("termobox", false);
        p.remove("net_custom");
        p.remove("ip");
        p.remove("gw");
        p.remove("mask");
        p.end();
        sendText(client, 200, "OK: вернётся IP из config.h, перезагрузка");
        client.stop();
        delay(1000);
        ESP.restart();
        return;
    }
    IPAddress nip, ngw = gateway, nmask = subnet;
    if (!getParam(request, "ip", v) || !nip.fromString(v)) {
        sendText(client, 400, "ERR: ip");
        return;
    }
    if (getParam(request, "gw", v) && v.length() && !ngw.fromString(v)) {
        sendText(client, 400, "ERR: gw");
        return;
    }
    if (getParam(request, "mask", v) && v.length() && !nmask.fromString(v)) {
        sendText(client, 400, "ERR: mask");
        return;
    }
    saveNetwork(nip, ngw, nmask);
    sendText(client, 200, "OK: " + nip.toString() + " restart");
    client.stop();
    delay(1000);
    ESP.restart();
}

void handleRoot(EthernetClient& client) {
    String body = "Termobox " + String(BOX_ID) + ", firmware " + FIRMWARE_VERSION + "\n"
                  "GET /status /data /camera /ten /sensors /logs /datetime\n"
                  "GET /setpoint?value=X /pid?kp=&ki=&kd= /control?on=0|1\n"
                  "GET /camera?on=1|0  /camera?auto=1  /camera?reboot=1&ms=10000\n"
                  "GET /sensors?set=cam&addr=28FF...  /sensors?reset=1\n"
                  "GET /settime?dt=YYYY-MM-DDTHH:MM:SS  /network?ip=&gw=&mask=\n"
                  "GET /update (обновление прошивки)  /reset_w5500 /reset_esp32\n";
    sendResponse(client, "200 OK", "text/plain", body);
}

void handleRequest(EthernetClient& client) {
    client.setTimeout(WEB_TIMEOUT_MS);
    String request = client.readStringUntil('\n');
    request.trim();
    if (request.length() == 0) return;
    webRequestCount++;
    Serial.printf("[ВЕБ] '%s' (куча %u)\n", request.c_str(), esp_get_free_heap_size());

    if (request.startsWith("POST /update")) {
        handleUpdateUpload(client);
    }
    else if (request.startsWith("GET /update")) {
        handleUpdatePage(client);
    }
    else if (request.startsWith("GET /reset_w5500")) {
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
    else if (request.startsWith("GET /datetime")) {
        sendText(client, 200,
                 "{\"time\":\"" + get_time() + "\",\"date\":\"" + get_date() + "\"}",
                 "application/json");
    }
    else if (request.startsWith("GET /data")) {
        handleData(client);
    }
    else if (request.startsWith("GET /ten")) {
        handleTen(client, request);
    }
    else if (request.startsWith("GET /camera")) {
        handleCamera(client, request);
    }
    else if (request.startsWith("GET /sensors")) {
        handleSensors(client, request);
    }
    else if (request.startsWith("GET /status")) {
        handleStatus(client);
    }
    else if (request.startsWith("GET /control")) {
        handleControl(client, request);
    }
    else if (request.startsWith("GET /settime")) {
        handleSetTime(client, request);
    }
    else if (request.startsWith("GET /network")) {
        handleNetwork(client, request);
    }
    else if (request.startsWith("GET / ") || request.startsWith("GET /?")) {
        handleRoot(client);
    }
    else {
        sendText(client, 404, "404 Not Found");
    }
}

void resetEthernetHardware() {
    Serial.println("[ВЕБ] Сброс W5500...");
    pinMode(W5500_RST, OUTPUT);
    digitalWrite(W5500_RST, LOW);
    delay(200);
    digitalWrite(W5500_RST, HIGH);
    delay(500);
    digitalWrite(SD_CS, HIGH);
    delayMicroseconds(10);
    Ethernet.init(W5500_CS);
    Ethernet.begin(mac, ip, dns, gateway, subnet);
    delay(500);
    server.begin();
    Serial.print("[ВЕБ] IP: ");
    Serial.println(Ethernet.localIP());
    webErrorCount = 0;
}
