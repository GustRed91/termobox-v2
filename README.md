# Термобокс v2

Проект термобокса: прошивки ESP32 (Arduino / PlatformIO), сервер сбора логов и вспомогательные утилиты.

## Структура репозитория

| Путь | Что это |
|---|---|
| `Termobox/termocontrol_1.4.0 … 1.10.0` | Основная прошивка управления боксом, по одной папке на версию (Arduino IDE). Датчики DS18B20, MPU9250, SD-карта, RTC, PID-регулятор, Ethernet W5500 |
| `Termobox/termobox` | Модульная версия прошивки (C++: `sensors`, `control`, `storage`, `rtc_time`, `web`, `cli`) |
| `Termobox/termobox_2.0.0` | Итерация 2.0: модульная прошивка + Python-серверы (`serverETH.py`, `serverESP32.py`, `server_log.py`) |
| `Termobox/pio-esp32-ethernet-ota` | Проект PlatformIO: Ethernet W5500 + OTA-обновление (ArduinoOTA), два окружения `esp32dev` / `esp32dev_ota` |
| `Termobox/ThermoControl` | Ранняя версия прошивки, разбитая на `.ino`-файлы (задачи, JSON, CSS, MPU9250, DS1302) |
| `ServerLogESP32/server_log_esp32.py` | Сервер приёма логов с устройств |
| `ServerLogESP32/LogCollector` | Программа сбора логов на C# (`LogCollector.cs`) |
| `ServerLogESP32/LogCollector-cpp` | Библиотека сбора логов на C++ для встраивания в другие программы |
| `firmware/Termobox_v2.2` | **Актуальная прошивка 2.2** для ESP32-C6: защита ТЭНа, реле камер, назначение датчиков через веб, OTA `/update` |
| `docs/TESTING_v2.2.md` | Инструкция по проверке прошивки 2.2 и логера |
| `docs/FLASH_v2.2.md` | Как прошить ESP32-C6: Arduino IDE, библиотеки, USB, OTA |
| `docs/CHANGES_v2.2.md` | Отличия 2.2 от рабочей прошивки 2.1 |
| `multimetr` | Python-утилита `ESP32_Monitor` (v1–v3) для обмена с устройством + спецификации PyInstaller |
| `Esp32-Web-Update` | Библиотека OTA-обновления прошивки через веб-интерфейс |
| `termocontrol_1.7.0`, `TEST_EthernetOTA_ESP32C6` | Отдельные скетчи: версия 1.7.0 и тест Ethernet/OTA на ESP32-C6 |

## Прошивка 2.2

Актуальная версия — `firmware/Termobox_v2.2` (ESP32-C6 Super Mini, W5500, SD,
4×DS18B20, RTC, ПИД, защита ТЭНа, реле питания камер на GPIO15, OTA `/update`,
назначение датчиков через `/sensors`). Сборка и команды — в
`firmware/Termobox_v2.2/README.md`, проверка — в `docs/TESTING_v2.2.md`.

## Сборка

**Прошивки в Arduino IDE** — папка версии (`termocontrol_1.10.0` и т.п.) содержит одноимённый `.ino`; нужные библиотеки: OneWire, DallasTemperature, MPU9250_WE, ArduinoJson, RTClib, GyverPID, Ethernet, SD, SPI.

**PlatformIO** — папка `Termobox/pio-esp32-ethernet-ota`:

```
pio run              # сборка
pio run -t upload    # прошивка
```

Зависимости подтягиваются из `lib_deps`: `jandrassy/ArduinoOTA`, `maxgerhardt/Ethernet`.

**Python-утилиты** — `multimetr/`, `ServerLogESP32/`:

```
python -m venv .venv
.venv\Scripts\activate
pip install pyserial matplotlib requests
python multimetr/multimetr_v2.py       # GUI-монитор (tkinter, pyserial, matplotlib)
python ServerLogESP32/server_log_esp32.py
```

Для сборки `.exe` используются спецификации PyInstaller: `ESP32_Monitor*.spec`.

## Что не хранится в репозитории

См. `.gitignore`. Исключены: `.venv/`, `build/`, `dist/`, `.pio/`, `__pycache__/`, логи и измерения (`*.log`, `sensor_log.txt`), бинарные артефакты (`*.exe`, `*.map`).

История вложенных git-репозиториев, которые были в папках до создания этого репозитория, сохранена локально в каталогах `*.local-backup/` и в репозиторий не попадает.

## Железо

ESP32 Dev Module, Ethernet W5500 (CS 4, RST 34), DS18B20 на OneWire, MPU9250 по I2C (адрес 0x69), SD-карта по SPI (CS 5), RTC.
