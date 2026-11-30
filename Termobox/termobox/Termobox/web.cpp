#include "web.h"
#include "types.h"
#include "storage.h"
#include "control.h"
#include "rtc_time.h"

/**
 * Отправляет строку из PROGMEM клиенту.
 * @param client Ссылка на Ethernet клиент.
 * @param pgmStr Указатель на строку в PROGMEM.
 */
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

/**
 * Обрабатывает запрос перезагрузки W5500.
 * @param client Ссылка на Ethernet клиент.
 */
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

/**
 * Обрабатывает запрос перезагрузки ESP32.
 * @param client Ссылка на Ethernet клиент.
 */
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

/**
 * Обрабатывает запрос установки уставки температуры.
 * @param client Ссылка на Ethernet клиент.
 * @param request Строка HTTP запроса.
 */
void handleSetpoint(EthernetClient &client, String request) {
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
        data.temp_cam_target = newValue;
        PID.setpoint = newValue;
        Serial.printf("[WEB] Уставка обновлена: %.1f°C (сохранено)\n", newValue);
        String response = "OK: " + String(newValue, 1);
        client.println("HTTP/1.1 200 OK");
        client.println("Content-Type: text/plain; charset=utf-8");
        client.println("Connection: close");
        client.print("Content-Length: ");
        client.println(response.length());
        client.println();
        client.print(response);
}

/**
 * Обрабатывает запрос установки параметров ПИД.
 * @param client Ссылка на Ethernet клиент.
 * @param request Строка HTTP запроса.
 */
void handlePID(EthernetClient &client, String request) {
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
            KP = newKP;
            KI = newKI;
            KD = newKD;
            PID.Kp = KP;
            PID.Ki = KI;
            PID.Kd = KD;
            Serial.printf("[WEB] ПИД обновлен: KP=%.1f, KI=%.2f, KD=%.1f\n", KP, KI, KD);
            String response = "OK";
            client.println("HTTP/1.1 200 OK");
            client.println("Content-Type: text/plain; charset=utf-8");
            client.println("Connection: close");
            client.print("Content-Length: ");
            client.println(response.length());
            client.println();
            client.print(response);
    } else {
        float cKP = 0, cKI = 0, cKD = 0;
        cKP = KP;
        cKI = KI;
        cKD = KD;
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

/**
 * Обрабатывает запрос текущих данных системы.
 * Возвращает JSON с уставкой, температурой, нагревателем и ошибкой.
 * @param client Ссылка на Ethernet клиент.
 */
void handleData(EthernetClient &client) {
    float c = 0, t = 0, h = 0, a = 0;
    c = data.temp_cam_target;
    t = data.temp_cam_current;
    h = data.temp_ten_current;
    a = data.temp_cam_error;
    char json[128];
    int len = snprintf(json, sizeof(json), "{\"c\":%.2f,\"t\":%.2f,\"h\":%.2f,\"a\":%.2f}", c, t, h, a);
    client.println("HTTP/1.1 200 OK");
    client.println("Content-Type: application/json; charset=utf-8");
    client.println("Connection: close");
    client.print("Content-Length: ");
    client.println(len);
    client.println();
    client.print(json);
}

/**
 * Обрабатывает запрос текущего времени и даты.
 * Возвращает JSON с временем и датой.
 * @param client Ссылка на Ethernet клиент.
 */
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

/**
 * Обрабатывает запрос главной страницы (HTML интерфейс).
 * @param client Ссылка на Ethernet клиент.
 */
void handleRoot(EthernetClient &client) {
    size_t len = 0;
    client.println("HTTP/1.1 200 OK");
    client.println("Content-Type: text/html; charset=utf-8");
    client.println("Connection: close");
    client.print("Content-Length: ");
    client.println(len);
    client.println();
}

/**
 * Основной обработчик HTTP запросов.
 * Маршрутизирует запросы к соответствующим функциям.
 * @param client Ссылка на Ethernet клиент.
 */
void handleRequest(EthernetClient &client) {
    client.setTimeout(WEB_TIMEOUT_MS);
    String request = client.readStringUntil('\n');
    request.trim();
    if (request.length() == 0) {
        return;
    }
    webRequestCount++;
    Serial.printf("[WEB] Запрос: '%s' (Куча: %u)\n", request.c_str(), esp_get_free_heap_size());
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

/**
 * Выполняет аппаратный сброс Ethernet модуля W5500.
 * Переинициализирует Ethernet соединение.
 */
void resetEthernetHardware() {
    Serial.println("[WEB] Аппаратный сброс W5500...");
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
    Serial.print("[WEB] Новый IP: ");
    Serial.println(Ethernet.localIP());
    webErrorCount = 0;
}

/**
 * Проверяет Ethernet соединения.
 * При потере связи пытается восстановить.
 */
void checkEthernet() {
    IPAddress localIP = Ethernet.localIP();
    if (localIP[0] == 0) {
        Serial.println("[WEB] Связь потеряна! Попытка восстановления...");
        webErrorCount++;
        if (webErrorCount > 3) {
            resetEthernetHardware();
        }
    }
}

/**
 * Задача веб-сервера (FreeRTOS).
 * Обрабатывает входящие HTTP запросы.
 */
void logging(void* pvParameters) {
    Serial.println("[WEB] Задача запущена");
    unsigned long lastHealthCheck = 0;

    unsigned long lastWrite = 0;
    DATA_t localData;

    while(1) {
        if (currentTime - lastHealthCheck > 5000) {
            checkEthernet();
            lastHealthCheck = currentTime;
        }

        memcpy(&localData, (const void*)&data, sizeof(DATA_t));
        
        // Если пришло время записи
        if (currentTime - lastWrite >= UPDATE_INTERVAL_SD) {
            write_SD(&localData);
            lastWrite = currentTime;
        }

        if (webForceReset) {
            Serial.println("[WEB] Запрошен принудительный сброс");
            resetEthernetHardware();
            webForceReset = false;
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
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
        vTaskDelay(pdMS_TO_TICKS(TASK_DELAY_MS));
    }
}