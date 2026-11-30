// Мини-HTTP клиент и разбор ответов термобокса.
// C++11, без внешних библиотек. Windows (Winsock) и Linux/macOS (BSD-сокеты).
#pragma once

#include <map>
#include <stdexcept>
#include <string>

namespace termobox {

// Значения параметров прибора: ключ JSON -> значение строкой ("35.00", "1", "12:00:00").
typedef std::map<std::string, std::string> Values;

// Ошибка связи или ответ прибора с кодом 4xx/5xx (текст ошибки от прибора в what()).
class HttpError : public std::runtime_error {
public:
    HttpError(const std::string& msg, int status = 0) : std::runtime_error(msg), status_(status) {}
    int status() const { return status_; }  // 0 — нет ответа (таймаут, нет соединения)
private:
    int status_;
};

// GET http://host/path. host — "192.168.121.101" или "192.168.121.101:8080".
// Возвращает тело ответа. При ошибке бросает HttpError.
std::string httpGet(const std::string& host, const std::string& path, int timeoutSec);

// Разбор плоского JSON вида {"c":35.00,"time":"12:00:00","on":true}.
Values parseFlatJson(const std::string& json);

// Число с точкой как десятичным разделителем, независимо от локали программы.
std::string formatNumber(double v, int decimals = 3);

// Значение по ключу или "" если ключа нет.
std::string valueOf(const Values& v, const std::string& key);

}  // namespace termobox
