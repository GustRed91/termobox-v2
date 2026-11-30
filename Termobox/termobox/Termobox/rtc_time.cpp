#include "rtc_time.h"
#include "types.h"

/**
 * Инициализирует RTC DS1307.
 * Проверяет наличие модуля и устанавливает время компиляции, если RTC не работает.
 */
void initRTC() {
    Serial.println("Инициализация RTC...");
    if (!rtc1307.begin()) {
        Serial.println("RTC DS1307 не найден!");
    } else if (!rtc1307.isrunning()) {
        Serial.println("RTC не работает — установка времени");
        rtc1307.adjust(DateTime(F(__DATE__), F(__TIME__)));
    } else {
        Serial.println("RTC готов");
    }
    rtc1307.adjust(DateTime(F(__DATE__), F(__TIME__)));
}

/**
 * Возвращает текущее время в формате HH:MM:SS.
 * @return Строка с временем.
 */
String get_time(void) {
    String str;
    DateTime now = rtc1307.now();
    if (now.hour() < 10) str += "0" + String(now.hour()); else str += String(now.hour());
    str += ':';
    if (now.minute() < 10) str += "0" + String(now.minute()); else str += String(now.minute());
    str += ':';
    if (now.second() < 10) str += "0" + String(now.second()); else str += String(now.second());
    return str;
}

/**
 * Возвращает текущую дату в формате DD.MM.YYYY.
 * @return Строка с датой.
 */
String get_date(void) {
    String str;
    DateTime now = rtc1307.now();
    if (now.day() < 10) str += "0" + String(now.day()); else str += String(now.day());
    str += '.';
    if (now.month() < 10) str += "0" + String(now.month()); else str += String(now.month());
    str += '.';
    str += String(now.year());
    return str;
}

/**
 * Генерирует имя файла для логов на основе даты и параметров ПИД.
 * Формат: /DDMMYYYY_TARGET_KP_KI_KD
 * @return Строка с именем файла.
 */
String get_file_name(void) {
    String str = "/";
    DateTime now = rtc1307.now();
    if (now.day() < 10) str += "0" + String(now.day()); else str += String(now.day());
    if (now.month() < 10) str += "0" + String(now.month()); else str += String(now.month());
    str += String(now.year());
    str += "_";
    str += String(data.temp_cam_target);
    str += "_";
    str += String(KP);
    str += "_";
    str += String(KI);
    str += "_";
    str += String(KD);
    return str;
}