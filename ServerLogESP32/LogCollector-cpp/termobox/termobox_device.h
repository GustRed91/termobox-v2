// Один термобокс: чтение параметров и команды управления по сети.
#pragma once

#include <ctime>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "termobox_http.h"

namespace termobox {

enum class Firmware { Unknown, Legacy, V2 };

class Device {
public:
    Device(const std::string& name, const std::string& ip, int timeoutSec = 5);

    const std::string& name() const { return name_; }
    const std::string& ip() const { return ip_; }
    void setIp(const std::string& ip);
    int timeout() const { return timeoutSec_; }
    void setTimeout(int sec) { timeoutSec_ = sec > 0 ? sec : 5; }
    bool enabled() const { return enabled_; }
    void setEnabled(bool on) { enabled_ = on; }
    Firmware firmware() const;

    // Чтение всех параметров. Тип прошивки определяется сам:
    //  v2     — один запрос /status;
    //  старая — /data, /datetime и /pid (KP/KI/KD кэшируются).
    // Каждый запрос повторяется один раз при ошибке. Бросает HttpError, если связи нет.
    // Ключи: c, t, h, a, tb, ta, pid, kp, ki, kd, on, fw, date, time и др. (что отдаёт прибор).
    Values readStatus();

    // ---- Команды. Возвращают текст ответа прибора, при ошибке бросают HttpError. ----
    std::string setSetpoint(double celsius);                 // /setpoint?value=
    std::string setPid(double kp, double ki, double kd);     // /pid?kp=&ki=&kd=
    std::string setRegulation(bool on);                      // /control?on=1|0      (v2)
    std::string syncTime();                                  // время ПК -> часы бокса (v2)
    std::string setTime(const std::tm& localTime);           // /settime?dt=ГГГГ-ММ-ДДTЧЧ:ММ:СС (v2)
    // Смена IP по сети. Бокс перезагрузится с новым адресом; после этого вызовите setIp().  (v2)
    std::string setNetwork(const std::string& ip, const std::string& gateway,
                           const std::string& mask = "255.255.255.0");
    std::string resetW5500();                                // /reset_w5500
    std::string resetEsp32();                                // /reset_esp32
    std::string listSdFiles();                               // /logs
    // ---- Камера (прошивка 2.2) ----
    std::string cameraStatus();                              // /camera
    std::string setCameraPower(bool on);                     // /camera?on=1|0
    std::string setCameraAuto();                             // /camera?auto=1
    std::string rebootCamera();                              // /camera?reboot=1
    std::string setCameraParam(const std::string& name, double value); // /camera?tmin=...
    // ---- Датчики (прошивка 2.2) ----
    std::string sensors();                                   // /sensors?format=json
    std::string setSensorRole(const std::string& role, const std::string& addr);
    std::string clearSensorRole(const std::string& role);
    std::string resetSensorRoles();                          // /sensors?reset=1
    // Любой запрос, например command("/status")
    std::string command(const std::string& pathAndQuery);

private:
    std::string get(const std::string& path);
    std::string getRetry(const std::string& path);

    std::string name_;
    std::string ip_;
    int timeoutSec_;
    bool enabled_;

    mutable std::mutex mu_;
    Firmware fw_;
    int pollCount_;
    Values legacyPid_;
    bool refreshPid_;
};

typedef std::shared_ptr<Device> DevicePtr;

// Результат команды для одного бокса (для групповых операций)
struct CommandResult {
    DevicePtr device;
    bool ok;
    std::string text;  // ответ прибора или текст ошибки
};

// Синхронизация часов всех включённых боксов параллельно. Время берётся в момент отправки
// каждому боксу, чтобы задержки не копились. Возвращается после ответа всех боксов.
std::vector<CommandResult> syncTimeAll(const std::vector<DevicePtr>& devices);

// Время в формате прибора: ГГГГ-ММ-ДДTЧЧ:ММ:СС
std::string formatDeviceTime(const std::tm& t);
// Текущее локальное время (потокобезопасно)
std::tm localNow();

}  // namespace termobox
