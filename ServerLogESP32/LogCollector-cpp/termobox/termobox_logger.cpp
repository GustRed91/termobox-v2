#include "termobox_logger.h"

#include <chrono>
#include <cstdio>
#include <sys/stat.h>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <direct.h>
#else
#  include <errno.h>
#  include <sys/types.h>
#endif

namespace termobox {

namespace {

#ifdef _WIN32
std::wstring widen(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}
#endif

// fopen с путём в UTF-8 (на Windows через _wfopen, чтобы работали русские имена папок)
std::FILE* openFile(const std::string& path, const char* mode) {
#ifdef _WIN32
    return _wfopen(widen(path).c_str(), widen(mode).c_str());
#else
    return std::fopen(path.c_str(), mode);
#endif
}

bool isDir(const std::string& path) {
#ifdef _WIN32
    DWORD a = GetFileAttributesW(widen(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

std::string joinPath(const std::string& dir, const std::string& file) {
    if (dir.empty()) return file;
    char last = dir[dir.size() - 1];
    if (last == '/' || last == '\\') return dir + file;
#ifdef _WIN32
    return dir + "\\" + file;
#else
    return dir + "/" + file;
#endif
}

std::string fmtTime(const std::tm& t, const char* f) {
    char buf[64];
    std::strftime(buf, sizeof(buf), f, &t);
    return buf;
}

std::string joinRow(const std::vector<std::string>& cols, char sep, const Values& v) {
    std::string s;
    for (size_t i = 0; i < cols.size(); ++i) {
        if (i) s += sep;
        s += valueOf(v, cols[i]);
    }
    return s + "\n";
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    size_t start = 0;
    for (;;) {
        size_t p = s.find(sep, start);
        out.push_back(s.substr(start, p == std::string::npos ? std::string::npos : p - start));
        if (p == std::string::npos) break;
        start = p + 1;
    }
    return out;
}

// Колонки и разделитель из заголовка существующего файла (пусто — файла нет или он пустой).
// Новые файлы пишутся через запятую, старые (через ";") — в своём формате.
std::vector<std::string> readHeader(const std::string& file, char& sep) {
    sep = ',';
    std::vector<std::string> cols;
    std::FILE* f = openFile(file, "rb");
    if (!f) return cols;
    std::string header;
    int c;
    while ((c = std::fgetc(f)) != EOF && c != '\n' && header.size() < 1000)
        if (c != '\r' && c != 0xEF && c != 0xBB && c != 0xBF) header += (char)c;
    std::fclose(f);
    if (header.empty()) return cols;
    if (header.find(';') != std::string::npos) sep = ';';
    cols = split(header, sep);
    if (cols.size() <= 1) cols = Logger::csvColumns();
    return cols;
}

}  // namespace

bool makeDirs(const std::string& path) {
    if (path.empty() || isDir(path)) return true;
    size_t p = path.find_last_of("/\\");
    if (p != std::string::npos && p > 0) {
        std::string parent = path.substr(0, p);
        if (!(parent.size() == 2 && parent[1] == ':')) makeDirs(parent);  // "C:" не создаём
    }
#ifdef _WIN32
    _wmkdir(widen(path).c_str());
#else
    mkdir(path.c_str(), 0755);
#endif
    return isDir(path);
}

const std::vector<std::string>& Logger::csvColumns() {
    static const std::vector<std::string> cols = {
        "timestamp", "date", "time", "c",  "t",  "h",  "a",  "tb", "ta",
        "pid", "pwm", "ten_state", "ten_avg", "kp", "ki", "kd", "on",
        "fault", "relay", "cam_state", "cam_latched", "cam_reboots",
        "up", "ip", "mac", "fw"};
    return cols;
}

Logger::Logger(const LoggerSettings& s) : settings_(s), running_(false) {}

Logger::~Logger() { stop(); }

DevicePtr Logger::addDevice(const std::string& name, const std::string& ip, bool enabled) {
    std::lock_guard<std::mutex> lock(mu_);
    DevicePtr d = std::make_shared<Device>(name, ip, settings_.timeoutSec);
    d->setEnabled(enabled);
    devices_.push_back(d);
    return d;
}

void Logger::removeDevice(const std::string& name) {
    std::lock_guard<std::mutex> lock(mu_);
    for (size_t i = 0; i < devices_.size(); ++i)
        if (devices_[i]->name() == name) {
            devices_.erase(devices_.begin() + (long)i);
            return;
        }
}

std::vector<DevicePtr> Logger::devices() const {
    std::lock_guard<std::mutex> lock(mu_);
    return devices_;
}

DevicePtr Logger::device(const std::string& name) const {
    std::lock_guard<std::mutex> lock(mu_);
    for (size_t i = 0; i < devices_.size(); ++i)
        if (devices_[i]->name() == name) return devices_[i];
    return DevicePtr();
}

LoggerSettings Logger::settings() const {
    std::lock_guard<std::mutex> lock(mu_);
    return settings_;
}

void Logger::setSettings(const LoggerSettings& s) {
    std::lock_guard<std::mutex> lock(mu_);
    settings_ = s;
    for (size_t i = 0; i < devices_.size(); ++i) devices_[i]->setTimeout(s.timeoutSec);
}

void Logger::onLog(LogCallback cb) {
    std::lock_guard<std::mutex> lock(mu_);
    logCb_ = cb;
}

void Logger::onStatus(StatusCallback cb) {
    std::lock_guard<std::mutex> lock(mu_);
    statusCb_ = cb;
}

std::string Logger::fullLogDir() const {
    std::lock_guard<std::mutex> lock(mu_);
    return settings_.logDir;
}

void Logger::start() {
    if (running_) return;
    makeDirs(fullLogDir());
    running_ = true;
    thread_ = std::thread(&Logger::loop, this);
}

void Logger::stop() {
    if (!running_ && !thread_.joinable()) return;
    {
        std::lock_guard<std::mutex> lock(wakeMu_);
        running_ = false;
    }
    wakeCv_.notify_all();
    if (thread_.joinable()) thread_.join();
    flushPending();
}

void Logger::loop() {
    LoggerSettings s = settings();
    log("Сбор запущен. Интервал " + std::to_string(s.intervalSec) + " с, папка: " + s.logDir);
    while (running_) {
        std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
        pollOnce();
        int interval = settings().intervalSec;
        if (interval < 1) interval = 1;
        std::unique_lock<std::mutex> lock(wakeMu_);
        wakeCv_.wait_until(lock, started + std::chrono::seconds(interval), [this] { return !running_; });
    }
    log("Сбор остановлен.");
}

void Logger::pollOnce() {
    // Все боксы опрашиваются параллельно: медленный бокс не задерживает остальные
    std::vector<DevicePtr> list = devices();
    std::vector<std::thread> workers;
    for (size_t i = 0; i < list.size(); ++i) {
        if (!list[i]->enabled()) continue;
        DevicePtr d = list[i];
        workers.push_back(std::thread([this, d] { poll(d); }));
    }
    for (size_t i = 0; i < workers.size(); ++i) workers[i].join();
    flushPending();
}

void Logger::poll(const DevicePtr& dev) {
    Values data;
    try {
        data = dev->readStatus();
    } catch (const std::exception& e) {
        log("[" + dev->name() + "] ОШИБКА связи: " + e.what());
        StatusCallback cb;
        {
            std::lock_guard<std::mutex> lock(mu_);
            cb = statusCb_;
        }
        if (cb) cb(dev, false, Values(), e.what());
        return;
    }

    std::tm now = localNow();
    data["timestamp"] = fmtTime(now, "%Y-%m-%d %H:%M:%S");
    std::string file = joinPath(fullLogDir(), "log_" + dev->name() + "_" + fmtTime(now, "%Y-%m-%d") + ".csv");
    {
        std::lock_guard<std::mutex> lock(fileMu_);
        std::vector<Values>& rows = pending_[file];
        rows.push_back(data);
        if (rows.size() > 100000) rows.erase(rows.begin());
    }
    flushPending();

    StatusCallback cb;
    {
        std::lock_guard<std::mutex> lock(mu_);
        cb = statusCb_;
    }
    if (cb) cb(dev, true, data, std::string());
}

// Пишет накопленные строки. Если файл занят — строки остаются в памяти
// и будут дописаны, когда файл освободится (например, закроют Excel).
void Logger::flushPending() {
    std::vector<std::string> messages;
    {
        std::lock_guard<std::mutex> lock(fileMu_);
        std::map<std::string, std::vector<Values> >::iterator it = pending_.begin();
        while (it != pending_.end()) {
            const std::string& file = it->first;
            std::vector<Values>& rows = it->second;
            if (rows.empty()) {
                it = pending_.erase(it);
                continue;
            }
            char sep;
            std::vector<std::string> cols = readHeader(file, sep);
            // Файлы старого формата больше не дописываем: переименовываем в .old
            // и начинаем новый файл с расширенным заголовком.
            const std::vector<std::string>& want = csvColumns();
            if (!cols.empty() && cols != want) {
                if (std::rename(file.c_str(), (file + ".old").c_str()) == 0) {
                    cols.clear();
                    sep = ',';
                } else {
                    messages.push_back("Не удалось переименовать старый CSV (закрыт?): " + file +
                                       ". Новые поля в этот файл не пишутся.");
                }
            }
            std::FILE* f = openFile(file, "ab");
            if (!f) {
                if (!lockedReported_[file]) {
                    lockedReported_[file] = true;
                    messages.push_back("Файл занят (открыт в Excel?): " + file +
                                       ". Данные копятся в памяти и допишутся позже.");
                }
                ++it;
                continue;
            }
            std::string out;
            if (cols.empty()) {
                cols = csvColumns();
                for (size_t i = 0; i < cols.size(); ++i) out += (i ? "," : "") + cols[i];
                out += "\n";
            }
            for (size_t i = 0; i < rows.size(); ++i) out += joinRow(cols, sep, rows[i]);
            bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
            ok = std::fclose(f) == 0 && ok;
            if (!ok) {
                if (!lockedReported_[file]) {
                    lockedReported_[file] = true;
                    messages.push_back("ОШИБКА записи файла " + file);
                }
                ++it;
                continue;
            }
            if (lockedReported_[file]) {
                lockedReported_.erase(file);
                messages.push_back("Файл снова доступен, дописано строк: " + std::to_string(rows.size()) + " (" +
                                   file + ")");
            }
            it = pending_.erase(it);
        }
    }
    for (size_t i = 0; i < messages.size(); ++i) log(messages[i]);
}

void Logger::log(const std::string& msg) {
    std::tm now = localNow();
    LogCallback cb;
    bool toFile;
    {
        std::lock_guard<std::mutex> lock(mu_);
        cb = logCb_;
        toFile = settings_.writeProgramLog;
    }
    if (cb) cb(fmtTime(now, "%H:%M:%S") + "  " + msg);
    if (toFile) appendDayFile("program_log", msg);
}

void Logger::addComment(const std::string& text) {
    std::string t = text;
    for (size_t i = 0; i < t.size(); ++i)
        if (t[i] == '\r' || t[i] == '\n') t[i] = ' ';
    size_t a = t.find_first_not_of(' '), b = t.find_last_not_of(' ');
    if (a == std::string::npos) return;
    t = t.substr(a, b - a + 1);
    appendDayFile("comments", t);
    log("КОММЕНТАРИЙ: " + t);
}

// Дописывает строку «дата время  текст» в <папка логов>/<имя>_<ГГГГ-ММ-ДД>.txt
void Logger::appendDayFile(const std::string& prefix, const std::string& text) {
    std::tm now = localNow();
    std::string dir = fullLogDir();
    makeDirs(dir);
    std::string file = joinPath(dir, prefix + "_" + fmtTime(now, "%Y-%m-%d") + ".txt");
    std::FILE* f = openFile(file, "ab");
    if (!f) return;  // файл занят — пропускаем, в колбэке журнал всё равно виден
    std::fseek(f, 0, SEEK_END);
    if (std::ftell(f) == 0) std::fwrite("\xEF\xBB\xBF", 1, 3, f);  // BOM, чтобы Блокнот понял UTF-8
    std::string line = fmtTime(now, "%Y-%m-%d %H:%M:%S") + "  " + text + "\r\n";
    std::fwrite(line.data(), 1, line.size(), f);
    std::fclose(f);
}

void Logger::syncTimeAll() {
    std::vector<DevicePtr> list = devices();
    log("Синхронизация часов на всех боксах...");
    std::vector<CommandResult> res = termobox::syncTimeAll(list);
    for (size_t i = 0; i < res.size(); ++i)
        log("[" + res[i].device->name() + "] Синхронизация часов: " +
            (res[i].ok ? (res[i].text.empty() ? std::string("OK") : res[i].text) : "ОШИБКА " + res[i].text));
}

}  // namespace termobox
