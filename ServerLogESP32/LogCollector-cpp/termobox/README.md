# Библиотека термобоксов на C++

Исходники логера на C++ для встраивания в другую программу. В библиотеке нет окна, только логика `ESP32_LogCollector.exe`:

- опрос боксов по сети, прошивки v2 и старой (тип определяется сам);
- запись CSV в том же формате, что у программы (`log_<имя>_<дата>.csv`, разделитель `,`, десятичная точка);
- журнал программы (`program_log_<дата>.txt`) и комментарии к эксперименту (`comments_<дата>.txt`);
- управление по сети: уставка, ПИД, регулирование вкл/выкл, часы одного бокса и всех сразу, смена IP, перезагрузка;
- связь по USB (COM-порт): запись IP, часы, уставка, ПИД, чтение всех параметров.

Требования: C++11, без внешних библиотек. Подходит для Windows 7 и новее (MSVC 2015+, MinGW) и для Linux.

## Файлы

| Файл | Что внутри |
|---|---|
| `src/termobox.h` | Общий заголовок, подключайте его |
| `src/termobox_http.*` | HTTP-запросы и разбор JSON-ответов бокса |
| `src/termobox_device.*` | Класс `Device`: один бокс, чтение и команды |
| `src/termobox_logger.*` | Класс `Logger`: опрос всех боксов по таймеру, CSV, журнал, комментарии |
| `src/termobox_serial.*` | Класс `SerialPort`: команды по USB |
| `example/main.cpp` | Консольный пример |
| `CMakeLists.txt` | Сборка библиотеки и примера |

## Как подключить

Скопируйте папку `src` в проект и добавьте четыре `.cpp` в сборку. На Windows подключите `ws2_32.lib`. В MSVC включите ключ `/utf-8`, потому что исходники в UTF-8. Если проект на CMake, достаточно строк:

```cmake
add_subdirectory(termobox)          # папка LogCollector/cpp
target_link_libraries(myapp termobox)
```

Сборка примера вручную:

```
g++ -std=c++11 -Isrc src/*.cpp example/main.cpp -pthread -o termobox_example                  (Linux)
g++ -std=c++11 -Isrc src/*.cpp example/main.cpp -static -lws2_32 -o termobox_example.exe     (MinGW)
```

## Пример

```cpp
#include "termobox.h"
using namespace termobox;

LoggerSettings s;
s.intervalSec = 10;          // опрос раз в 10 с
s.logDir = "C:\\logs";       // папка для CSV и журналов

Logger logger(s);
DevicePtr box1 = logger.addDevice("device1", "192.168.121.101");
logger.addDevice("device2", "192.168.121.112");

logger.onLog([](const std::string& line) { /* показать в окне */ });
logger.onStatus([](const DevicePtr& d, bool ok, const Values& v, const std::string& err) {
    // v["t"] — T камеры, v["c"] — уставка, v["pid"] — выход ПИД и т.д.
});

logger.start();                     // фоновый сбор

box1->setSetpoint(37.5);            // уставка
box1->setPid(10, 0.5, 2);           // ПИД
box1->setRegulation(false);         // регулирование ВЫКЛ
box1->syncTime();                   // часы бокса = время ПК
logger.syncTimeAll();               // часы всех боксов
logger.addComment("Начат нагрев");  // комментарий к эксперименту

logger.stop();
```

Запись IP по USB:

```cpp
SerialPort usb;
usb.open("COM3");
usb.setNetwork("192.168.121.105", "192.168.121.1");
```

## Что важно знать

- Колбэки `onLog` и `onStatus` вызываются из рабочих потоков. В программе с окном передайте данные в поток интерфейса (например, `PostMessage` в WinAPI или `QMetaObject::invokeMethod` в Qt).
- Команды `Device` (уставка, ПИД и т.д.) блокируют вызывающий поток до ответа бокса, не дольше таймаута. Из интерфейса вызывайте их в отдельном потоке.
- При ошибке связи или ответе бокса с ошибкой бросается `HttpError`, текст ошибки в `what()`.
- Если CSV открыт в Excel, строки копятся в памяти и дописываются, когда файл закроют.
- Команды `setRegulation`, `syncTime`, `setNetwork` есть только в прошивке v2.
- Ключи параметров совпадают с JSON бокса: `c` уставка, `t` T камеры, `h` T ТЭНа, `a` ошибка, `tb` T корпуса, `ta` T окружающей среды, `pid` выход ПИД (0-255), `kp`, `ki`, `kd`, `on` регулирование, `fault` отказы датчика камеры, `up` время работы, `ip`, `mac`, `fw` версия прошивки.
