// Сбор логов с нескольких термобоксов в CSV, журнал программы и комментарии к эксперименту.
// Формат файлов тот же, что у ESP32_LogCollector.exe:
//   <папка>/log_<имя>_<ГГГГ-ММ-ДД>.csv   — данные, разделитель ",", десятичная точка;
//   <папка>/program_log_<ГГГГ-ММ-ДД>.txt — журнал программы;
//   <папка>/comments_<ГГГГ-ММ-ДД>.txt    — комментарии к эксперименту.
#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "termobox_device.h"

namespace termobox {

struct LoggerSettings {
    int intervalSec = 10;          // секунд между опросами
    int timeoutSec = 5;            // секунд на HTTP-запрос
    std::string logDir = "logs";   // папка для файлов (UTF-8)
    bool writeProgramLog = true;   // писать журнал в program_log_*.txt
};

class Logger {
public:
    // Сообщение журнала (уже с временем: "ЧЧ:ММ:СС  текст")
    typedef std::function<void(const std::string& line)> LogCallback;
    // Результат опроса бокса: ok=false — нет связи (values пустые, error — причина)
    typedef std::function<void(const DevicePtr& dev, bool ok, const Values& values, const std::string& error)>
        StatusCallback;

    explicit Logger(const LoggerSettings& s = LoggerSettings());
    ~Logger();

    // Колонки CSV (первые семь — как у прежнего скрипта)
    static const std::vector<std::string>& csvColumns();

    // ---- Настройка (до start() или между stop()/start()) ----
    DevicePtr addDevice(const std::string& name, const std::string& ip, bool enabled = true);
    void removeDevice(const std::string& name);
    std::vector<DevicePtr> devices() const;
    DevicePtr device(const std::string& name) const;  // nullptr если нет
    LoggerSettings settings() const;
    void setSettings(const LoggerSettings& s);

    // Колбэки вызываются из рабочих потоков. В GUI перешлите их в поток интерфейса.
    void onLog(LogCallback cb);
    void onStatus(StatusCallback cb);

    // ---- Сбор ----
    void start();             // фоновый опрос всех включённых боксов каждые intervalSec
    void stop();              // ждёт окончания текущего опроса и дописывает файлы
    bool running() const { return running_; }
    void pollOnce();          // один опрос всех боксов (синхронно, без start())

    // ---- Журнал и комментарии ----
    void log(const std::string& msg);              // в колбэк и в program_log_*.txt
    void addComment(const std::string& text);      // в comments_*.txt и в журнал

    // ---- Групповые команды с записью в журнал ----
    void syncTimeAll();       // часы всех включённых боксов = время ПК

private:
    void loop();
    void poll(const DevicePtr& dev);
    void flushPending();
    void appendDayFile(const std::string& prefix, const std::string& text);
    std::string fullLogDir() const;

    mutable std::mutex mu_;          // devices_, settings_, колбэки
    std::vector<DevicePtr> devices_;
    LoggerSettings settings_;
    LogCallback logCb_;
    StatusCallback statusCb_;

    std::atomic<bool> running_;
    std::thread thread_;
    std::mutex wakeMu_;
    std::condition_variable wakeCv_;

    // Строки, которые не удалось записать (файл открыт в Excel и т.п.)
    std::mutex fileMu_;
    std::map<std::string, std::vector<Values> > pending_;
    std::map<std::string, bool> lockedReported_;
};

// Создание папки со всеми родительскими (путь UTF-8). true — папка есть.
bool makeDirs(const std::string& path);

}  // namespace termobox
