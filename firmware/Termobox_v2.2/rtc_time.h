#ifndef RTC_TIME_H
#define RTC_TIME_H

#include "config.h"

void initRTC();
String get_time(void);
String get_date(void);
String get_file_name(void);
// Устанавливает время RTC из строки "ГГГГ-ММ-ДД ЧЧ:ММ:СС"
bool set_datetime(const String &s);

#endif
