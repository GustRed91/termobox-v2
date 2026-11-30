#include "storage.h"
#include "types.h"
#include "rtc_time.h"
#include "protection.h"
#include "camera.h"
#include <string.h>

/**
 * Добавляет строку данных в файл на SD.
 */
void appendFile(fs::FS& fs, const char* path, const DATA_t* d) {
    record = "ct " + get_time() +
        " st " + String(currentTime / 1000) +
        " tamb " + String(d->temp_amb_current) +
        " tbox " + String(d->temp_box_current) +
        " tcam " + String(d->temp_cam_current) +
        " te " + String(d->temp_cam_error) +
        " thot " + String(d->temp_ten_current) +
        " PID " + String(d->pid_output) +
        " pwm " + String((int)d->pwm_output) +
        " tenst " + String(tenStateName(d->ten_state)) +
        " tenavg " + String(d->ten_avg) +
        " relay " + String(camRelay() ? 1 : 0) +
        " cam " + String(camStateName(camState())) +
        " camrbt " + String((unsigned long)camReboots()) +
        " angX " + String(d->angle_x) +
        " angY " + String(d->angle_y) +
        " angZ " + String(d->angle_z) +
        " pitch " + String(d->pitch) +
        " roll " + String(d->roll) + "\r";

    File file = fs.open(path, FILE_APPEND);
    if (!file) {
        Serial.println("Не удалось открыть файл для добавления");
        return;
    }
    if (!file.print(record)) {
        Serial.println("Запись не удалась");
    }
    file.close();
}

void write_SD(const DATA_t* d) {
    String name = get_file_name() + ".txt";
    appendFile(SD, name.c_str(), d);
}

/**
 * Список файлов на SD (для /logs).
 */
void handleLogsList(EthernetClient& client) {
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
    Serial.printf("[ВЕБ] Список файлов: %d\n", count);
}
