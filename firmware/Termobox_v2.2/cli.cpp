#include "cli.h"
#include "types.h"
#include "rtc_time.h"
#include "protection.h"
#include "web.h"
#include "camera.h"
#include "sensors.h"
#include "ota.h"

static void printTenConfig() {
    Serial.println("\n=== ЗАЩИТА ТЭНА ===");
    Serial.printf("Состояние: %s\n", tenStateText(tenState()));
    Serial.printf("T_нагревателя: %.2f C, среднее %.2f C по %u значениям\n",
                  data.temp_ten_current, tenAverage(), tenAverageSamples());
    Serial.printf("ten_warn  %.1f  - выше: ШИМ снижается в 2 раза\n", tenCfg.warn);
    Serial.printf("ten_off   %.1f  - выше: ТЭН выключается\n", tenCfg.off);
    Serial.printf("ten_hyst  %.1f  - запас на остывание\n", tenCfg.hyst);
    Serial.printf("ten_avg   %.1f  - при ошибке датчика ТЭНа: выключить, если среднее выше\n", tenCfg.avg_limit);
    Serial.printf("ten_n     %u    - количество значений для среднего (1..%d)\n", tenCfg.avg_count, TEN_AVG_COUNT_MAX);
    Serial.println("===================\n");
}

static void printCamStatus() {
    Serial.println("\n=== КАМЕРА ===");
    Serial.printf("Состояние: %s\n", camStateText(camState()));
    Serial.printf("Реле: %s, залипание: %s, режим: %s, перезагрузок: %lu\n",
                  camRelay() ? "ВКЛ" : "ВЫКЛ", camLatched() ? "да" : "нет",
                  camManual() ? "ручной" : "авто", (unsigned long)camReboots());
    Serial.printf("T объектива: %.2f C, T бокса: %.2f C, уставка: %.1f C\n",
                  data.temp_cam_current, data.temp_box_current, data.temp_cam_target);
    Serial.printf("Пороги: вкл >= %.1f, выкл > %.1f, возврат < %.1f, бокс < %.1f (возврат > %.1f)\n",
                  camCfg.t_on_min, camCfg.t_off_max, camCfg.t_off_reset, camCfg.box_min, camCfg.box_reset);
    Serial.printf("Стабилизация: +/-%.1f C, %u с, импульс %u мс, таймаут %lu с\n",
                  camCfg.band, camCfg.hold_sec, camCfg.reboot_ms, (unsigned long)camCfg.timeout_sec);
    Serial.println("==============\n");
}

static void setTenParam(const String& name, float value) {
    TenConfig cfg = tenCfg;
    if (name == "ten_warn") cfg.warn = value;
    else if (name == "ten_off") cfg.off = value;
    else if (name == "ten_hyst") cfg.hyst = value;
    else if (name == "ten_avg") cfg.avg_limit = value;
    else if (name == "ten_n") cfg.avg_count = (uint16_t)value;
    String err;
    if (!tenValidateConfig(cfg, err)) {
        Serial.printf("Ошибка: %s. Настройка не изменена.\n", err.c_str());
        return;
    }
    tenCfg = cfg;
    tenSaveConfig();
    Serial.println("Сохранено в памяти платы.");
    printTenConfig();
}

static void printHelp() {
    Serial.println("\n=== Доступные команды ===");
    Serial.println("on / off          - регулирование ВКЛ/ВЫКЛ (off выключает ТЭН)");
    Serial.println("set X.X           - уставка температуры (-20..50)");
    Serial.println("pid K K K         - коэффициенты ПИД");
    Serial.println("status            - полный статус");
    Serial.println("version           - версия прошивки");
    Serial.println("json              - все параметры одной строкой JSON");
    Serial.println("ip A.B.C.D [шлюз] [маска] - сменить IP и перезагрузиться");
    Serial.println("time ГГГГ-ММ-ДД ЧЧ:ММ:СС - установить часы (как settime)");
    Serial.println("cam               - состояние камеры и реле");
    Serial.println("cam on / cam off  - ручное включение/выключение питания камеры");
    Serial.println("cam auto          - вернуть автоматический режим");
    Serial.println("cam reboot        - импульс перезагрузки камеры (10 с)");
    Serial.println("cam_set ИМЯ ЗНАЧ  - tmin tmax tmaxr boxmin boxr band hold reboot timeout");
    Serial.println("ten               - настройки защиты ТЭНа");
    Serial.println("ten_warn X / ten_off X / ten_hyst X / ten_avg X / ten_n N");
    Serial.println("ten_default       - сброс защиты ТЭНа");
    Serial.println("sensors           - список датчиков и роли");
    Serial.println("sensor_set РОЛЬ АДРЕС - ten amb cam box, адрес 16 hex");
    Serial.println("sensor_clear РОЛЬ - снять роль");
    Serial.println("sensor_reset      - адреса из прошивки");
    Serial.println("settime ГГГГ-ММ-ДД ЧЧ:ММ:СС - установить часы");
    Serial.println("otapass ПАРОЛЬ    - пароль обновления по сети");
    Serial.println("heap / web_reset / list_files / help");
    Serial.println("=========================\n");
}

void handleSerial() {
    if (!Serial.available()) return;
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    if (cmd.length() == 0) return;
    Serial.printf("[CMD] %s\n", cmd.c_str());

    if (cmd == "on") {
        applyPusk(true);
        saveSettings();
        Serial.println("Управление: ВКЛ");
    }
    else if (cmd == "off") {
        applyPusk(false);
        saveSettings();
        Serial.println("Управление: ВЫКЛ, ТЭН выключен");
    }
    else if (cmd == "graph") {
        graph = 1;
        Serial.println("Режим графика: ВКЛ");
    }
    else if (cmd == "monitor") {
        graph = 0;
        Serial.println("Режим монитора: ВКЛ");
    }
    else if (cmd == "list_files") {
        Serial.println("\n=== ФАЙЛЫ НА SD ===");
        File root = SD.open("/");
        if (root) {
            File file = root.openNextFile();
            while (file) {
                if (!file.isDirectory()) Serial.printf(" %s (%u байт)\n", file.name(), file.size());
                file = root.openNextFile();
            }
            root.close();
        }
        Serial.println("===================\n");
    }
    else if (cmd == "status") {
        Serial.println("\n=== СТАТУС ===");
        Serial.printf("Термобокс N%d, прошивка %s\n", BOX_ID, FIRMWARE_VERSION);
        Serial.printf("Дата и время: %s %s\n", get_date().c_str(), get_time().c_str());
        Serial.printf("T окружения: %.1f C\n", data.temp_amb_current);
        Serial.printf("T корпуса: %.1f C\n", data.temp_box_current);
        Serial.printf("T объектива: %.1f C\n", data.temp_cam_current);
        Serial.printf("T нагревателя: %.1f C\n", data.temp_ten_current);
        Serial.printf("Уставка: %.1f C, ошибка: %.1f C\n", data.temp_cam_target, data.temp_cam_error);
        Serial.printf("ПИД: %.1f, ШИМ: %d, защита ТЭНа: %s\n", data.pid_output,
                      (int)data.pwm_output, tenStateText(tenState()));
        Serial.printf("Камера: реле %s, %s, перезагрузок %lu\n", camRelay() ? "ВКЛ" : "ВЫКЛ",
                      camStateText(camState()), (unsigned long)camReboots());
        Serial.printf("IP: %s, MAC: %02X:%02X:%02X:%02X:%02X:%02X\n", Ethernet.localIP().toString().c_str(),
                      mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        Serial.println("================\n");
    }
    else if (cmd == "version") {
        Serial.printf("Прошивка %s, коробка %d\n", FIRMWARE_VERSION, BOX_ID);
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
                PID.Kp = KP; PID.Ki = KI; PID.Kd = KD;
                saveSettings();
                Serial.printf("ПИД: KP=%.1f KI=%.2f KD=%.1f\n", KP, KI, KD);
            }
        }
    }
    else if (cmd.startsWith("set ")) {
        float val = cmd.substring(4).toFloat();
        if (val >= TEMP_MIN && val <= TEMP_MAX) {
            data.temp_cam_target = val;
            PID.setpoint = val;
            saveSettings();
            Serial.printf("Уставка: %.1f C\n", val);
        } else {
            Serial.printf("Недопустимая уставка: %.1f\n", val);
        }
    }
    else if (cmd == "ten") {
        printTenConfig();
    }
    else if (cmd == "ten_default") {
        tenResetConfig();
        Serial.println("Защита ТЭНа сброшена.");
        printTenConfig();
    }
    else if (cmd.startsWith("ten_")) {
        int sp = cmd.indexOf(' ');
        String name = sp > 0 ? cmd.substring(0, sp) : cmd;
        if (sp < 0 || !(name == "ten_warn" || name == "ten_off" || name == "ten_hyst" ||
                        name == "ten_avg" || name == "ten_n")) {
            Serial.println("Формат: ten_warn X | ten_off X | ten_hyst X | ten_avg X | ten_n N");
        } else {
            setTenParam(name, cmd.substring(sp + 1).toFloat());
        }
    }
    else if (cmd == "cam") {
        printCamStatus();
    }
    else if (cmd.startsWith("cam ")) {
        String a = cmd.substring(4);
        a.trim();
        if (a == "on") {
            String msg, warn;
            camManualOn(msg, warn);
            String extra = warn.length() ? " (ВНИМАНИЕ: " + warn + ")" : String("");
            Serial.println("Камера: ВКЛ" + extra);
        } else if (a == "off") {
            String msg;
            camManualOff(msg);
            Serial.println("Камера: ВЫКЛ");
        } else if (a == "auto") {
            camAuto();
            Serial.println("Камера: авто");
        } else if (a == "reboot") {
            Serial.println("Камера: " + camReboot());
        } else {
            Serial.println("cam on | cam off | cam auto | cam reboot");
        }
    }
    else if (cmd.startsWith("cam_set ")) {
        String rest = cmd.substring(8);
        int sp = rest.indexOf(' ');
        if (sp < 0) { Serial.println("cam_set ИМЯ ЗНАЧЕНИЕ"); return; }
        String name = rest.substring(0, sp);
        float v = rest.substring(sp + 1).toFloat();
        String err;
        if (camSetParam(name, v, err)) { Serial.println("Сохранено."); printCamStatus(); }
        else Serial.println("Ошибка: " + err);
    }
    else if (cmd == "sensors") {
        sensorPrintAll();
    }
    else if (cmd.startsWith("sensor_set ")) {
        String rest = cmd.substring(11);
        int sp = rest.indexOf(' ');
        String role = sp > 0 ? rest.substring(0, sp) : rest;
        String addr = sp > 0 ? rest.substring(sp + 1) : "";
        String err;
        if (sensorSetRole(role, addr, err)) { Serial.println("OK"); sensorPrintAll(); }
        else Serial.println("Ошибка: " + err);
    }
    else if (cmd.startsWith("sensor_clear ")) {
        String err;
        if (sensorClearRole(cmd.substring(13), err)) Serial.println("OK");
        else Serial.println("Ошибка: " + err);
    }
    else if (cmd == "sensor_reset") {
        sensorResetRoles();
    }
    else if (cmd == "json") {
        Serial.print("JSON ");
        Serial.println(statusJson());
    }
    else if (cmd.startsWith("ip ")) {
        char a[20] = "", g[20] = "", m[20] = "";
        int n = sscanf(cmd.c_str() + 3, "%19s %19s %19s", a, g, m);
        IPAddress nip, ngw = gateway, nmask = subnet;
        if (n >= 1 && nip.fromString(a) && (n < 2 || ngw.fromString(g)) && (n < 3 || nmask.fromString(m))) {
            saveNetwork(nip, ngw, nmask);
            Serial.println("IP сохранён, перезагрузка...");
            delay(500);
            ESP.restart();
        } else {
            Serial.println("Ошибка. Формат: ip 192.168.121.101 [шлюз] [маска]");
        }
    }
    else if (cmd.startsWith("time ")) {
        if (set_datetime(cmd.substring(5))) Serial.printf("Часы: %s %s\n", get_date().c_str(), get_time().c_str());
        else Serial.println("Формат: time 2026-11-30 12:30:00");
    }
    else if (cmd.startsWith("settime ")) {
        if (set_datetime(cmd.substring(8))) Serial.printf("Часы: %s %s\n", get_date().c_str(), get_time().c_str());
        else Serial.println("Формат: settime 2026-11-06 14:30:00");
    }
    else if (cmd.startsWith("otapass ")) {
        if (setOtaPassword(cmd.substring(8))) Serial.println("Пароль обновления сохранён");
        else Serial.println("Пароль: 4..32 символа");
    }
    else if (cmd == "heap") {
        Serial.printf("Свободная память: %u байт\n", esp_get_free_heap_size());
    }
    else if (cmd == "web_reset") {
        resetEthernetHardware();
    }
    else if (cmd == "help") {
        printHelp();
    }
    else {
        Serial.printf("Неизвестная команда: %s ('help')\n", cmd.c_str());
    }
}
