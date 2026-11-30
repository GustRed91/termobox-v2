#include "termobox_device.h"

#include <chrono>
#include <cstdio>
#include <thread>

namespace termobox {

std::tm localNow() {
    std::time_t now = std::time(nullptr);
    std::tm t;
#ifdef _WIN32
    localtime_s(&t, &now);
#else
    localtime_r(&now, &t);
#endif
    return t;
}

std::string formatDeviceTime(const std::tm& t) {
    char buf[80];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
                  t.tm_hour, t.tm_min, t.tm_sec);
    return buf;
}

Device::Device(const std::string& name, const std::string& ip, int timeoutSec)
    : name_(name), ip_(ip), timeoutSec_(timeoutSec > 0 ? timeoutSec : 5), enabled_(true),
      fw_(Firmware::Unknown), pollCount_(0), refreshPid_(true) {}

void Device::setIp(const std::string& ip) {
    std::lock_guard<std::mutex> lock(mu_);
    ip_ = ip;
    fw_ = Firmware::Unknown;
}

Firmware Device::firmware() const {
    std::lock_guard<std::mutex> lock(mu_);
    return fw_;
}

std::string Device::get(const std::string& path) {
    std::string ip;
    {
        std::lock_guard<std::mutex> lock(mu_);
        ip = ip_;
    }
    return httpGet(ip, path, timeoutSec_);
}

// Один запрос с одной повторной попыткой
std::string Device::getRetry(const std::string& path) {
    try {
        return get(path);
    } catch (const HttpError& e) {
        if (e.status() != 0) throw;  // прибор ответил ошибкой — повтор не поможет
        std::this_thread::sleep_for(std::chrono::seconds(1));
        return get(path);
    }
}

Values Device::readStatus() {
    Firmware fw;
    int count;
    {
        std::lock_guard<std::mutex> lock(mu_);
        fw = fw_;
        count = pollCount_++;
    }

    // Тип прошивки определяем при первом опросе и перепроверяем раз в 30 опросов
    if (fw == Firmware::Unknown || count % 30 == 0) {
        Values st = parseFlatJson(getRetry("/status"));
        bool v2 = st.count("c") && st.count("fw");
        {
            std::lock_guard<std::mutex> lock(mu_);
            fw_ = v2 ? Firmware::V2 : Firmware::Legacy;
        }
        if (v2) return st;
    } else if (fw == Firmware::V2) {
        Values st = parseFlatJson(getRetry("/status"));
        if (!st.count("c")) throw HttpError("прибор вернул пустой ответ");
        return st;
    }

    // Старая прошивка: три отдельных запроса
    Values data = parseFlatJson(getRetry("/data"));
    if (!data.count("c")) throw HttpError("прибор вернул пустой ответ");
    try {
        Values dt = parseFlatJson(getRetry("/datetime"));
        data.insert(dt.begin(), dt.end());
    } catch (const HttpError&) {
        // дата/время необязательны
    }
    bool needPid;
    {
        std::lock_guard<std::mutex> lock(mu_);
        needPid = refreshPid_ || legacyPid_.empty() || count % 6 == 0;
    }
    if (needPid) {
        try {
            Values pid = parseFlatJson(getRetry("/pid"));
            std::lock_guard<std::mutex> lock(mu_);
            legacyPid_ = pid;
            refreshPid_ = false;
        } catch (const HttpError&) {
        }
    }
    {
        std::lock_guard<std::mutex> lock(mu_);
        for (Values::const_iterator it = legacyPid_.begin(); it != legacyPid_.end(); ++it) data[it->first] = it->second;
    }
    data["fw"] = "legacy";
    return data;
}

std::string Device::command(const std::string& pathAndQuery) { return get(pathAndQuery); }

std::string Device::setSetpoint(double celsius) { return get("/setpoint?value=" + formatNumber(celsius)); }

std::string Device::setPid(double kp, double ki, double kd) {
    std::string r = get("/pid?kp=" + formatNumber(kp, 6) + "&ki=" + formatNumber(ki, 6) + "&kd=" + formatNumber(kd, 6));
    std::lock_guard<std::mutex> lock(mu_);
    refreshPid_ = true;
    return r;
}

std::string Device::setRegulation(bool on) { return get(on ? "/control?on=1" : "/control?on=0"); }

std::string Device::setTime(const std::tm& t) { return get("/settime?dt=" + formatDeviceTime(t)); }

std::string Device::syncTime() { return setTime(localNow()); }

std::string Device::setNetwork(const std::string& ip, const std::string& gateway, const std::string& mask) {
    return get("/network?ip=" + ip + "&gw=" + gateway + "&mask=" + mask);
}

std::string Device::resetW5500() { return get("/reset_w5500"); }
std::string Device::resetEsp32() { return get("/reset_esp32"); }
std::string Device::listSdFiles() { return get("/logs"); }

std::string Device::cameraStatus() { return get("/camera"); }
std::string Device::setCameraPower(bool on) { return get(on ? "/camera?on=1" : "/camera?on=0"); }
std::string Device::setCameraAuto() { return get("/camera?auto=1"); }
std::string Device::rebootCamera() { return get("/camera?reboot=1"); }
std::string Device::setCameraParam(const std::string& name, double value) {
    return get("/camera?" + name + "=" + formatNumber(value));
}

std::string Device::sensors() { return get("/sensors?format=json"); }
std::string Device::setSensorRole(const std::string& role, const std::string& addr) {
    return get("/sensors?set=" + role + "&addr=" + addr);
}
std::string Device::clearSensorRole(const std::string& role) { return get("/sensors?clear=" + role); }
std::string Device::resetSensorRoles() { return get("/sensors?reset=1"); }

std::vector<CommandResult> syncTimeAll(const std::vector<DevicePtr>& devices) {
    std::vector<CommandResult> results;
    for (size_t i = 0; i < devices.size(); ++i)
        if (devices[i] && devices[i]->enabled()) {
            CommandResult r;
            r.device = devices[i];
            r.ok = false;
            results.push_back(r);
        }

    std::vector<std::thread> workers;
    for (size_t i = 0; i < results.size(); ++i) {
        CommandResult* r = &results[i];
        workers.push_back(std::thread([r] {
            try {
                r->text = r->device->syncTime();
                size_t b = r->text.find_last_not_of(" \r\n\t");
                r->text.erase(b == std::string::npos ? 0 : b + 1);
                r->ok = true;
            } catch (const std::exception& e) {
                r->text = e.what();
            }
        }));
    }
    for (size_t i = 0; i < workers.size(); ++i) workers[i].join();
    return results;
}

}  // namespace termobox
