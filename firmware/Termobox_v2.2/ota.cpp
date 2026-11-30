#include "ota.h"
#include "types.h"
#include "web.h"
#include <Update.h>
#include <Preferences.h>

volatile bool otaInProgress = false;

static const char OTA_PAGE[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="ru"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Обновление прошивки</title>
<style>
body{font-family:sans-serif;max-width:480px;margin:24px auto;padding:0 16px}
input,button{font-size:16px;margin:6px 0;width:100%;box-sizing:border-box;padding:8px}
progress{width:100%;height:20px}
#msg{margin-top:12px;white-space:pre-wrap}
</style></head><body>
<h2>Обновление прошивки термобокса</h2>
<p id="cur"></p>
<p>Файл .bin: в Arduino IDE «Скетч → Экспорт бинарного файла».<br>
На время обновления нагреватель выключается, после загрузки бокс перезагрузится.</p>
<input type="file" id="f" accept=".bin">
<input type="password" id="pw" placeholder="Пароль">
<button id="go">Загрузить</button>
<progress id="pr" value="0" max="100" hidden></progress>
<div id="msg"></div>
<script>
fetch('/status').then(r=>r.json()).then(s=>{cur.textContent='Сейчас: прошивка '+s.fw+', IP '+s.ip;}).catch(()=>{});
go.onclick=function(){
  var file=f.files[0];
  if(!file){msg.textContent='Выберите файл .bin';return;}
  if(!/\.bin$/i.test(file.name)){msg.textContent='Нужен файл с расширением .bin';return;}
  var x=new XMLHttpRequest();
  x.open('POST','/update');
  x.setRequestHeader('Content-Type','application/octet-stream');
  x.setRequestHeader('X-Password',pw.value);
  x.upload.onprogress=function(e){if(e.lengthComputable){pr.value=e.loaded*100/e.total;}};
  x.onload=function(){
    msg.textContent=x.responseText;
    if(x.status==200){msg.textContent+='\nЖдём перезагрузку...';setTimeout(function(){location.reload();},15000);}
  };
  x.onerror=function(){msg.textContent='Связь прервалась. Проверьте /status через минуту: если версия старая, повторите.';};
  pr.hidden=false;pr.value=0;go.disabled=true;msg.textContent='Загрузка...';
  x.send(file);
};
</script></body></html>
)HTML";

static void otaReply(EthernetClient &client, int code, const String &body) {
    client.print("HTTP/1.1 ");
    if (code == 200) client.println("200 OK");
    else if (code == 401) client.println("401 Unauthorized");
    else if (code == 413) client.println("413 Payload Too Large");
    else client.println("400 Bad Request");
    client.println("Content-Type: text/plain; charset=utf-8");
    client.println("Connection: close");
    client.print("Content-Length: ");
    client.println(body.length());
    client.println();
    client.print(body);
    client.flush();
}

String getOtaPassword() {
    Preferences p;
    p.begin("termobox", true);
    String pw = p.getString("otapw", OTA_PASSWORD_DEFAULT);
    p.end();
    return pw;
}

bool setOtaPassword(const String &pw) {
    if (pw.length() < 4 || pw.length() > 32) return false;
    Preferences p;
    p.begin("termobox", false);
    p.putString("otapw", pw);
    p.end();
    return true;
}

void handleUpdatePage(EthernetClient &client) {
    client.println("HTTP/1.1 200 OK");
    client.println("Content-Type: text/html; charset=utf-8");
    client.println("Connection: close");
    client.print("Content-Length: ");
    client.println(strlen_P(OTA_PAGE));
    client.println();
    sendProgmem(client, OTA_PAGE);
}

// Выключить нагреватель на время записи во flash (без изменения сохранённого вкл/выкл)
static void heaterOff() {
    analogWrite(TEN_PIN, 0);
    data.pid_output = 0;
}

void handleUpdateUpload(EthernetClient &client) {
    // Первая строка запроса уже прочитана в handleRequest, читаем заголовки
    long contentLength = -1;
    String password = "";
    unsigned long t0 = millis();
    while (client.connected() && millis() - t0 < 3000) {
        String line = client.readStringUntil('\n');
        line.trim();
        if (line.length() == 0) break;  // пустая строка — конец заголовков
        String lower = line;
        lower.toLowerCase();
        if (lower.startsWith("content-length:")) {
            contentLength = line.substring(15).toInt();
        } else if (lower.startsWith("x-password:")) {
            password = line.substring(11);
            password.trim();
        }
    }

    if (password != getOtaPassword()) {
        Serial.println("[OTA] Неверный пароль");
        otaReply(client, 401, "Неверный пароль");
        return;
    }
    if (contentLength <= 0) {
        otaReply(client, 400, "Нет Content-Length или пустой файл");
        return;
    }
    if (!Update.begin(contentLength, U_FLASH)) {
        String err = String("Нельзя начать обновление: ") + Update.errorString() +
                     "\nПроверьте схему разделов (Tools > Partition Scheme с OTA) и размер файла.";
        Serial.println("[OTA] " + err);
        otaReply(client, Update.getError() == UPDATE_ERROR_SIZE ? 413 : 400, err);
        return;
    }

    Serial.printf("[OTA] Начало обновления, %ld байт. ТЭН выключен.\n", contentLength);
    otaInProgress = true;
    heaterOff();
    digitalWrite(SD_CS, HIGH);  // SD не трогаем, шина только у W5500

    uint8_t buf[1024];
    long received = 0;
    unsigned long lastData = millis();
    int lastPct = -1;
    while (received < contentLength) {
        int avail = client.available();
        if (avail > 0) {
            int n = client.read(buf, min((long)sizeof(buf), min((long)avail, contentLength - received)));
            if (n > 0) {
                if (Update.write(buf, n) != (size_t)n) break;
                received += n;
                lastData = millis();
                int pct = received * 100 / contentLength;
                if (pct / 10 != lastPct / 10) {
                    Serial.printf("[OTA] %d%%\n", pct);
                    lastPct = pct;
                }
            }
        } else {
            if (!client.connected() || millis() - lastData > OTA_DATA_TIMEOUT_MS) break;
            vTaskDelay(pdMS_TO_TICKS(1));  // даём поработать системным задачам
        }
    }

    if (received != contentLength || !Update.end(true)) {
        String err = String("Ошибка обновления: получено ") + received + " из " + contentLength +
                     " байт. " + Update.errorString() + "\nСтарая прошивка осталась, бокс работает как раньше.";
        Serial.println("[OTA] " + err);
        Update.abort();
        otaInProgress = false;
        otaReply(client, 400, err);
        return;
    }

    Serial.println("[OTA] Прошивка записана, перезагрузка...");
    otaReply(client, 200, "OK: прошивка записана, перезагрузка");
    delay(300);
    client.stop();
    delay(500);
    ESP.restart();
}
