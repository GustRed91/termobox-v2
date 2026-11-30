#include "termobox_serial.h"

#include <chrono>
#include <cstdio>
#include <thread>

#include "termobox_device.h"

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  include <dirent.h>
#  include <errno.h>
#  include <fcntl.h>
#  include <poll.h>
#  include <termios.h>
#  include <unistd.h>
#  include <cstring>
#endif

namespace termobox {

typedef std::chrono::steady_clock Clock;

#ifdef _WIN32

SerialPort::SerialPort() : handle_(INVALID_HANDLE_VALUE) {}

bool SerialPort::isOpen() const { return handle_ != INVALID_HANDLE_VALUE; }

void SerialPort::open(const std::string& port, int baud) {
    close();
    std::string path = "\\\\.\\" + port;  // нужно для COM10 и выше
    HANDLE h = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) throw SerialError("не удалось открыть " + port + " (занят другой программой?)");

    DCB dcb;
    ZeroMemory(&dcb, sizeof(dcb));
    dcb.DCBlength = sizeof(dcb);
    GetCommState(h, &dcb);
    dcb.BaudRate = (DWORD)baud;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fDtrControl = DTR_CONTROL_ENABLE;  // без DTR USB-CDC ESP32 не отдаёт данные
    dcb.fRtsControl = RTS_CONTROL_ENABLE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    if (!SetCommState(h, &dcb)) {
        CloseHandle(h);
        throw SerialError("не удалось настроить " + port);
    }
    COMMTIMEOUTS to;
    ZeroMemory(&to, sizeof(to));
    to.ReadIntervalTimeout = MAXDWORD;  // ReadFile возвращает сразу то, что есть
    to.WriteTotalTimeoutConstant = 2000;
    SetCommTimeouts(h, &to);
    PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR);
    handle_ = h;
}

void SerialPort::close() {
    if (isOpen()) CloseHandle((HANDLE)handle_);
    handle_ = INVALID_HANDLE_VALUE;
}

void SerialPort::sendLine(const std::string& cmd) {
    if (!isOpen()) throw SerialError("порт не открыт");
    std::string s = cmd + "\n";
    DWORD written = 0;
    if (!WriteFile((HANDLE)handle_, s.data(), (DWORD)s.size(), &written, nullptr) || written != s.size())
        throw SerialError("ошибка отправки в порт");
}

static std::string readNow(void* h) {
    std::string out;
    char buf[512];
    DWORD n = 0;
    while (ReadFile((HANDLE)h, buf, sizeof(buf), &n, nullptr) && n > 0) out.append(buf, n);
    return out;
}

std::vector<std::string> SerialPort::listPorts() {
    std::vector<std::string> ports;
    char target[512];
    for (int i = 1; i <= 64; ++i) {
        char name[16];
        std::snprintf(name, sizeof(name), "COM%d", i);
        if (QueryDosDeviceA(name, target, sizeof(target))) ports.push_back(name);
    }
    return ports;
}

#else  // POSIX

SerialPort::SerialPort() : fd_(-1) {}

bool SerialPort::isOpen() const { return fd_ >= 0; }

static speed_t toSpeed(int baud) {
    switch (baud) {
        case 9600: return B9600;
        case 19200: return B19200;
        case 38400: return B38400;
        case 57600: return B57600;
        default: return B115200;
    }
}

void SerialPort::open(const std::string& port, int baud) {
    close();
    int fd = ::open(port.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) throw SerialError("не удалось открыть " + port + ": " + std::strerror(errno));
    termios tio;
    std::memset(&tio, 0, sizeof(tio));
    tcgetattr(fd, &tio);
    cfmakeraw(&tio);
    cfsetispeed(&tio, toSpeed(baud));
    cfsetospeed(&tio, toSpeed(baud));
    tio.c_cflag |= CLOCAL | CREAD;
    tio.c_cc[VMIN] = 0;
    tio.c_cc[VTIME] = 0;
    if (tcsetattr(fd, TCSANOW, &tio) != 0) {
        ::close(fd);
        throw SerialError("не удалось настроить " + port);
    }
    tcflush(fd, TCIOFLUSH);
    fd_ = fd;
}

void SerialPort::close() {
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
}

void SerialPort::sendLine(const std::string& cmd) {
    if (!isOpen()) throw SerialError("порт не открыт");
    std::string s = cmd + "\n";
    size_t sent = 0;
    Clock::time_point deadline = Clock::now() + std::chrono::seconds(2);
    while (sent < s.size()) {
        ssize_t n = ::write(fd_, s.data() + sent, s.size() - sent);
        if (n > 0) {
            sent += (size_t)n;
        } else if (n < 0 && errno != EAGAIN && errno != EINTR) {
            throw SerialError("ошибка отправки в порт");
        } else if (Clock::now() > deadline) {
            throw SerialError("таймаут отправки в порт");
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }
}

static std::string readNow(int fd) {
    std::string out;
    char buf[512];
    ssize_t n;
    while ((n = ::read(fd, buf, sizeof(buf))) > 0) out.append(buf, (size_t)n);
    return out;
}

std::vector<std::string> SerialPort::listPorts() {
    std::vector<std::string> ports;
    DIR* d = opendir("/dev");
    if (!d) return ports;
    while (dirent* e = readdir(d)) {
        std::string n = e->d_name;
        if (n.compare(0, 6, "ttyACM") == 0 || n.compare(0, 6, "ttyUSB") == 0 || n.compare(0, 8, "cu.usbmo") == 0)
            ports.push_back("/dev/" + n);
    }
    closedir(d);
    return ports;
}

#endif

SerialPort::~SerialPort() { close(); }

std::string SerialPort::read(int waitMs) {
    if (!isOpen()) throw SerialError("порт не открыт");
    Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(waitMs);
    for (;;) {
#ifdef _WIN32
        std::string s = readNow(handle_);
#else
        std::string s = readNow(fd_);
#endif
        if (!s.empty() || Clock::now() >= deadline) return s;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

std::string SerialPort::request(const std::string& cmd, int quietMs, int maxMs) {
    read(0);  // отбросить старый вывод
    sendLine(cmd);
    std::string out;
    Clock::time_point end = Clock::now() + std::chrono::milliseconds(maxMs);
    Clock::time_point lastData = Clock::now();
    while (Clock::now() < end) {
        std::string s = read(50);
        if (!s.empty()) {
            out += s;
            lastData = Clock::now();
        } else if (!out.empty() && Clock::now() - lastData >= std::chrono::milliseconds(quietMs)) {
            break;
        }
    }
    return out;
}

std::string SerialPort::setTime(const std::tm& t) {
    char buf[80];
    std::snprintf(buf, sizeof(buf), "time %04d-%02d-%02d %02d:%02d:%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
                  t.tm_hour, t.tm_min, t.tm_sec);
    return request(buf);
}

std::string SerialPort::setSetpoint(double celsius) { return request("set " + formatNumber(celsius, 2)); }

std::string SerialPort::setPid(double kp, double ki, double kd) {
    return request("pid " + formatNumber(kp, 6) + " " + formatNumber(ki, 6) + " " + formatNumber(kd, 6));
}

Values SerialPort::readStatus() {
    std::string out = request("json", 200, 2000);
    size_t p = out.find("JSON {");
    if (p == std::string::npos) return Values();
    size_t e = out.find('\n', p);
    return parseFlatJson(out.substr(p + 5, e == std::string::npos ? std::string::npos : e - p - 5));
}

std::string SerialPort::syncTime() { return setTime(localNow()); }

std::string SerialPort::setNetwork(const std::string& ip, const std::string& gateway, const std::string& mask) {
    return request("ip " + ip + " " + gateway + " " + mask);
}

}  // namespace termobox
