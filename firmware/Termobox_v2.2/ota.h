#ifndef OTA_H
#define OTA_H

#include "config.h"

// Обновление прошивки по сети (Ethernet W5500).
//   GET  /update  — страница загрузки файла .bin в браузере
//   POST /update  — сам файл прошивки (тело запроса = содержимое .bin),
//                   пароль в заголовке X-Password
void handleUpdatePage(EthernetClient &client);
void handleUpdateUpload(EthernetClient &client);

// Пароль на обновление хранится в памяти платы (по умолчанию OTA_PASSWORD_DEFAULT)
String getOtaPassword();
bool setOtaPassword(const String &pw);

extern volatile bool otaInProgress;

#endif
