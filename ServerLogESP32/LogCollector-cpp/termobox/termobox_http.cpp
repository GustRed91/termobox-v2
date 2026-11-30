#include "termobox_http.h"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <locale>
#include <mutex>
#include <sstream>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  ifdef _MSC_VER
#    pragma comment(lib, "ws2_32.lib")
#  endif
typedef SOCKET socket_t;
#  define TB_INVALID_SOCKET INVALID_SOCKET
#  define tb_close closesocket
#else
#  include <arpa/inet.h>
#  include <errno.h>
#  include <fcntl.h>
#  include <netdb.h>
#  include <netinet/in.h>
#  include <sys/select.h>
#  include <sys/socket.h>
#  include <sys/time.h>
#  include <unistd.h>
typedef int socket_t;
#  define TB_INVALID_SOCKET (-1)
#  define tb_close ::close
#endif

namespace termobox {

namespace {

#ifdef _WIN32
void initSockets() {
    static std::once_flag once;
    std::call_once(once, [] {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
    });
}
#else
void initSockets() {}
#endif

// Закрывает сокет при выходе из области видимости
struct SocketGuard {
    socket_t s;
    explicit SocketGuard(socket_t s_) : s(s_) {}
    ~SocketGuard() { if (s != TB_INVALID_SOCKET) tb_close(s); }
};

void setBlocking(socket_t s, bool blocking) {
#ifdef _WIN32
    u_long nb = blocking ? 0 : 1;
    ioctlsocket(s, FIONBIO, &nb);
#else
    int fl = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, blocking ? (fl & ~O_NONBLOCK) : (fl | O_NONBLOCK));
#endif
}

// Ждёт готовности сокета на чтение/запись не дольше timeoutSec
bool waitSocket(socket_t s, bool forWrite, int timeoutSec) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(s, &set);
    timeval tv;
    tv.tv_sec = timeoutSec;
    tv.tv_usec = 0;
    int r = select((int)s + 1, forWrite ? nullptr : &set, forWrite ? &set : nullptr, nullptr, &tv);
    return r > 0;
}

socket_t connectTo(const std::string& host, const std::string& port, int timeoutSec) {
    addrinfo hints;
    std::memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), port.c_str(), &hints, &res) != 0 || !res)
        throw HttpError("неверный адрес " + host);

    socket_t s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s == TB_INVALID_SOCKET) {
        freeaddrinfo(res);
        throw HttpError("не удалось создать сокет");
    }
    setBlocking(s, false);
    int rc = ::connect(s, res->ai_addr, (int)res->ai_addrlen);
    freeaddrinfo(res);
    if (rc != 0) {
        bool inProgress;
#ifdef _WIN32
        inProgress = WSAGetLastError() == WSAEWOULDBLOCK;
#else
        inProgress = errno == EINPROGRESS;
#endif
        if (!inProgress || !waitSocket(s, true, timeoutSec)) {
            tb_close(s);
            throw HttpError("нет соединения с " + host + " (таймаут " + std::to_string(timeoutSec) + " с)");
        }
        int err = 0;
        socklen_t len = sizeof(err);
        getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&err, &len);
        if (err != 0) {
            tb_close(s);
            throw HttpError("нет соединения с " + host);
        }
    }
    setBlocking(s, true);
    return s;
}

void sendAll(socket_t s, const std::string& data, int timeoutSec) {
    size_t sent = 0;
    while (sent < data.size()) {
        if (!waitSocket(s, true, timeoutSec)) throw HttpError("таймаут отправки запроса");
        int n = ::send(s, data.data() + sent, (int)(data.size() - sent), 0);
        if (n <= 0) throw HttpError("ошибка отправки запроса");
        sent += (size_t)n;
    }
}

}  // namespace

std::string httpGet(const std::string& hostPort, const std::string& path, int timeoutSec) {
    initSockets();
    if (timeoutSec <= 0) timeoutSec = 5;

    std::string host = hostPort, port = "80";
    size_t colon = hostPort.find(':');
    if (colon != std::string::npos) {
        host = hostPort.substr(0, colon);
        port = hostPort.substr(colon + 1);
    }

    SocketGuard g(connectTo(host, port, timeoutSec));
    sendAll(g.s, "GET " + path + " HTTP/1.0\r\nHost: " + host + "\r\nConnection: close\r\n\r\n", timeoutSec);

    // Читаем до закрытия соединения прибором (или до Content-Length)
    std::string resp;
    char buf[2048];
    long contentLength = -1;
    size_t headerEnd = std::string::npos;
    for (;;) {
        if (!waitSocket(g.s, false, timeoutSec)) {
            if (headerEnd != std::string::npos && contentLength < 0) break;  // нет длины — берём что пришло
            throw HttpError("таймаут ответа от " + host);
        }
        int n = ::recv(g.s, buf, sizeof(buf), 0);
        if (n < 0) throw HttpError("ошибка чтения ответа от " + host);
        if (n == 0) break;
        resp.append(buf, (size_t)n);
        if (resp.size() > 4 * 1024 * 1024) throw HttpError("слишком большой ответ от " + host);
        if (headerEnd == std::string::npos) {
            headerEnd = resp.find("\r\n\r\n");
            if (headerEnd != std::string::npos) {
                std::string head = resp.substr(0, headerEnd);
                for (size_t i = 0; i < head.size(); ++i) head[i] = (char)std::tolower((unsigned char)head[i]);
                size_t p = head.find("content-length:");
                if (p != std::string::npos) contentLength = std::strtol(head.c_str() + p + 15, nullptr, 10);
            }
        }
        if (headerEnd != std::string::npos && contentLength >= 0 &&
            resp.size() >= headerEnd + 4 + (size_t)contentLength)
            break;
    }

    if (headerEnd == std::string::npos) throw HttpError("некорректный ответ от " + host);

    int status = 0;
    size_t sp = resp.find(' ');
    if (sp != std::string::npos && sp < headerEnd) status = std::atoi(resp.c_str() + sp + 1);
    std::string body = resp.substr(headerEnd + 4);
    if (contentLength >= 0 && body.size() > (size_t)contentLength) body.resize((size_t)contentLength);

    if (status >= 400) {
        // Ответ с ошибкой (400 и т.п.) — вернуть текст ошибки от прибора
        size_t a = body.find_first_not_of(" \r\n\t"), b = body.find_last_not_of(" \r\n\t");
        std::string msg = a == std::string::npos ? "HTTP " + std::to_string(status) : body.substr(a, b - a + 1);
        throw HttpError(msg, status);
    }
    return body;
}

Values parseFlatJson(const std::string& json) {
    Values res;
    size_t i = 0, n = json.size();
    while (i < n) {
        if (json[i] != '"') { ++i; continue; }
        size_t end = json.find('"', i + 1);
        if (end == std::string::npos) break;
        std::string key = json.substr(i + 1, end - i - 1);
        i = end + 1;
        size_t j = i;
        while (j < n && std::isspace((unsigned char)json[j])) ++j;
        if (j >= n || json[j] != ':') continue;  // это было строковое значение, не ключ
        ++j;
        while (j < n && std::isspace((unsigned char)json[j])) ++j;
        if (j >= n) break;
        if (json[j] == '"') {
            size_t e = json.find('"', j + 1);
            if (e == std::string::npos) break;
            res[key] = json.substr(j + 1, e - j - 1);
            i = e + 1;
        } else {
            size_t e = j;
            while (e < n && json[e] != ',' && json[e] != '}' && json[e] != ']' &&
                   !std::isspace((unsigned char)json[e]))
                ++e;
            if (e > j) res[key] = json.substr(j, e - j);
            i = e;
        }
    }
    return res;
}

std::string formatNumber(double v, int decimals) {
    std::ostringstream os;
    os.imbue(std::locale::classic());
    os.setf(std::ios::fixed);
    os.precision(decimals);
    os << v;
    std::string s = os.str();
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s[s.size() - 1] == '0') s.erase(s.size() - 1);
        if (!s.empty() && s[s.size() - 1] == '.') s.erase(s.size() - 1);
    }
    if (s == "-0") s = "0";
    return s;
}

std::string valueOf(const Values& v, const std::string& key) {
    Values::const_iterator it = v.find(key);
    return it == v.end() ? std::string() : it->second;
}

}  // namespace termobox
