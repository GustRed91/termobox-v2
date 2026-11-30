#include "storage.h"
#include "types.h"
#include "rtc_time.h"
#include <string.h>


/**
 * Добавляет запись данных в файл на файловой системе.
 * Формирует строку лога и записывает её в конец файла.
 * @param fs Ссылка на файловую систему (SD).
 * @param path Путь к файлу.
 * @param data Указатель на структуру данных.
 */
void appendFile(fs::FS &fs, const char *path, const DATA_t *data) {
    // Формируем строку записи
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
        Serial.println("Не удалось открыть файл для добавления");
        return;
    }
    if (!file.print(record)) {
        Serial.println("Запись не удалась");
    }
    file.close();
}

/**
 * Записывает данные на SD-карту в файл с именем на основе даты.
 * @param data Указатель на структуру данных.
 */
void write_SD(const DATA_t *data) {
    String name = get_file_name() + ".txt";
    appendFile(SD, name.c_str(), data);
}


/**
 * Обрабатывает запрос списка файлов на SD-карте.
 * Возвращает JSON с именами и размерами файлов.
 * @param client Ссылка на Ethernet клиент.
 */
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
    Serial.printf("[ВЕБ] Список файлов: %d файлов\n", count);
}