// Связь с термобоксом по USB (виртуальный COM-порт, 115200 бод).
// Нужна прошивка v2. Команды бокса: status, json, help, on, off, set <уставка>, pid <kp> <ki> <kd>,
// time ГГГГ-ММ-ДД ЧЧ:ММ:СС, ip <IP> <шлюз> <маска>.
#pragma once

#include <ctime>
#include <stdexcept>
#include <string>
#include <vector>

#include "termobox_http.h"

namespace termobox {

class SerialError : public std::runtime_error {
public:
    explicit SerialError(const std::string& m) : std::runtime_error(m) {}
};

class SerialPort {
public:
    SerialPort();
    ~SerialPort();
    SerialPort(const SerialPort&) = delete;
    SerialPort& operator=(const SerialPort&) = delete;

    // port: "COM3" на Windows, "/dev/ttyACM0" на Linux. Бросает SerialError.
    void open(const std::string& port, int baud = 115200);
    void close();
    bool isOpen() const;

    // Отправляет строку и перевод строки
    void sendLine(const std::string& cmd);
    // Читает то, что пришло, ожидая не дольше waitMs (0 — не ждать)
    std::string read(int waitMs = 0);
    // Отправляет команду и собирает ответ, пока бокс не замолчит на quietMs
    std::string request(const std::string& cmd, int quietMs = 300, int maxMs = 3000);

    // ---- Команды бокса ----
    std::string status() { return request("status"); }
    std::string help() { return request("help"); }
    std::string setRegulation(bool on) { return request(on ? "on" : "off"); }
    std::string setSetpoint(double celsius);
    std::string setPid(double kp, double ki, double kd);
    // Все параметры, как по сети /status (команда json). Пусто, если бокс не ответил.
    Values readStatus();
    std::string setTime(const std::tm& localTime);
    std::string syncTime();  // время ПК
    // Записать IP в бокс (бокс перезагрузится с новым адресом)
    std::string setNetwork(const std::string& ip, const std::string& gateway,
                           const std::string& mask = "255.255.255.0");

    // Список COM-портов в системе
    static std::vector<std::string> listPorts();

private:
#ifdef _WIN32
    void* handle_;
#else
    int fd_;
#endif
};

}  // namespace termobox
