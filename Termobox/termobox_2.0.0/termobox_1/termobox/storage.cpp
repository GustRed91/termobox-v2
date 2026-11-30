#include "storage.h"
#include "types.h"
#include "rtc_time.h"
#include <string.h>

// ==================== РАБОТА С ФАЙЛАМИ ====================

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
        " roll " + String(data->roll) +
        " accX " + String(data->acc_x) +
        " accY " + String(data->acc_y) +
        " accZ " + String(data->acc_z) +
        " gyroX " + String(data->gyro_x) +
        " gyroY " + String(data->gyro_y) +
        " gyroZ " + String(data->gyro_z) + "\r";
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

// ==================== ЗАДАЧА ЗАПИСИ НА SD ====================
// Эта функция была отсутствовала, что вызывало ошибку линковки
void sd_write(void* pvParameters) {
    unsigned long lastWrite = 0;
    DATA_t localData;
    
    while(1) {
        // Пытаемся захватить мьютекс для безопасного копирования данных
        if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
            memcpy(&localData, (const void*)&data, sizeof(DATA_t));
            xSemaphoreGive(xMutex);
            
            // Если пришло время записи
            if (currentTime - lastWrite >= UPDATE_INTERVAL_SD) {
                write_SD(&localData);
                lastWrite = currentTime;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

// ==================== КОНФИГУРАЦИЯ ====================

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

// ==================== ВЕБ-ОБРАБОТЧИКИ ФАЙЛОВ ====================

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
    while (file && count < 100) {
        String name = file.name();
        if (!file.isDirectory()) {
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