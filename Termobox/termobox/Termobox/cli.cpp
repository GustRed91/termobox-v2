#include "cli.h"
#include "types.h"
#include "storage.h"
#include "sensors.h"
#include "control.h"

/**
 * Задача монитора последовательного порта (FreeRTOS).
 * Обрабатывает команды от пользователя через Serial.
 */
void serialMonitorTask(void* pvParameters) {
    String cmd = "";
    Serial.println("\n=== Монитор последовательного порта готов ===");
    Serial.println("Команды:");
    Serial.println("  on/off       - Запуск/остановка управления");
    Serial.println("  graph        - Включить режим графика");
    Serial.println("  monitor      - Включить режим монитора");
    Serial.println("  set X.X      - Установить уставку температуры");
    Serial.println("  pid K K K    - Установить коэффициенты ПИД (KP KI KD)");
    Serial.println("  heap         - Показать свободную память");
    Serial.println("  status       - Показать полный статус");
    Serial.println("  web_reset    - Принудительный сброс веб-сервера/Ethernet");
    Serial.println("  list_files   - Список всех файлов на SD");
    Serial.println("  help         - Показать все команды");
    Serial.println("==========================\n");
    
    while(1) {
        if (Serial.available()) {
            cmd = Serial.readStringUntil('\n');
            cmd.trim();
            if (cmd.length() > 0) {
                Serial.printf("[COMMAND] Получена: %s\n", cmd.c_str());
                if (cmd == "on") {
                    pusk = 1;
                    Serial.println("Управление: ВКЛ (сохранено)");
                }
                else if (cmd == "off") {
                    pusk = 0;
                    Serial.println("Управление: ВЫКЛ (сохранено)");
                }
                else if (cmd == "graph") {
                    graph = 1;
                    Serial.println("Режим графика: ВКЛ (сохранено)");
                }
                else if (cmd == "monitor") {
                    graph = 0;
                    Serial.println("Режим монитора: ВКЛ (сохранено)");
                }
                else if (cmd == "list_files") {
                    Serial.println("\n=== ФАЙЛЫ НА SD ===");
                    File root = SD.open("/");
                    if (root) {
                        File file = root.openNextFile();
                        while (file) {
                            if (!file.isDirectory()) {
                                Serial.printf(" %s (%u байт)\n", file.name(), file.size());
                            }
                            file = root.openNextFile();
                        }
                        root.close();
                    }
                    Serial.println("===================\n");
                }
                else if (cmd == "status") {
                Serial.println("\n=== СТАТУС СИСТЕМЫ ===");
                Serial.printf("Время работы: %lu сек\n", currentTime/1000);
                Serial.printf("T_окружения: %.1f°C\n", data.temp_amb_current);
                Serial.printf("T_корпуса: %.1f°C\n", data.temp_box_current);
                Serial.printf("T_камеры: %.1f°C\n", data.temp_cam_current);
                Serial.printf("T_нагревателя: %.1f°C\n", data.temp_ten_current);
                Serial.printf("Уставка: %.1f°C\n", data.temp_cam_target);
                Serial.printf("Ошибка: %.1f°C\n", data.temp_cam_error);
                Serial.printf("Выход ПИД: %.1f\n", data.pid_output);
                Serial.printf("Коэффициенты ПИД: KP=%.1f, KI=%.2f, KD=%.1f\n", KP, KI, KD);
                Serial.printf("Управление: %s\n", pusk ? "ВКЛ" : "ВЫКЛ");
                Serial.printf("Режим графика: %s\n", graph ? "ВКЛ" : "ВЫКЛ");
                Serial.printf("IP Ethernet: %s\n", Ethernet.localIP().toString().c_str());
                Serial.println("=====================\n");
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
                            KP = k1; KI = k2; KD = k3;
                            PID.Kp = KP;
                            PID.Ki = KI;
                            PID.Kd = KD;
                            xSemaphoreGive(xMutex);
                            Serial.printf("ПИД установлен: KP=%.1f, KI=%.2f, KD=%.1f (сохранено)\n", KP, KI, KD);
                        }
                    }
                }
                else if (cmd.startsWith("set ")) {
                    float val = cmd.substring(4).toFloat();
                    if (val >= TEMP_MIN && val <= TEMP_MAX) {
                        data.temp_cam_target = val;
                        PID.setpoint = val;
                        xSemaphoreGive(xMutex);
                        Serial.printf("Уставка установлена: %.1f°C (сохранено)\n", val);
                    } else {
                        Serial.printf("Недопустимая уставка: %.1f (диапазон: %.1f до %.1f)\n", val, TEMP_MIN, TEMP_MAX);
                    }
                }
                else if (cmd == "help") {
                    Serial.println("\n=== Доступные команды ===");
                    Serial.println("on/off       - Запуск/остановка управления");
                    Serial.println("graph        - Включить режим графика (вывод CSV)");
                    Serial.println("monitor      - Выключить режим графика");
                    Serial.println("set X.X      - Установить уставку температуры (-20 до 50)");
                    Serial.println("pid K K K    - Установить коэффициенты ПИД (KP KI KD)");
                    Serial.println("heap         - Показать свободную память");
                    Serial.println("status       - Показать полный статус системы");
                    Serial.println("web_reset    - Перезапустить Ethernet интерфейс");
                    Serial.println("save_config  - Принудительно сохранить конфигурацию на SD");
                    Serial.println("reset_config - Сбросить конфигурацию к умолчанию");
                    Serial.println("list_files   - Список всех файлов на SD-карте");
                    Serial.println("sensors      - Показать статус валидации датчиков");
                    Serial.println("reset_sensors- Сбросить все датчики температуры");
                    Serial.println("help         - Показать эту справку");
                    Serial.println("=========================\n");
                }
                else {
                    Serial.printf("Неизвестная команда: %s (введите 'help' для списка)\n", cmd.c_str());
                }
            }
            cmd = "";
        }
    }
}