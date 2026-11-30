import json
import time
import requests
from datetime import datetime
import os

# Настройки
DEVICES = [
    {
        "name": "device1",
        "ip": "192.168.121.101",
    },
    {
        "name": "device2",
        "ip": "192.168.121.112",
    },
]

LOG_DIR = "logs"
LOG_INTERVAL = 10          # секунд между опросами
REQUEST_TIMEOUT = 5        # секунд на HTTP-запрос

# Формируем полные URL для каждого устройства
for dev in DEVICES:
    dev["data_url"] = f"http://{dev['ip']}/data"
    dev["datetime_url"] = f"http://{dev['ip']}/datetime"


def fetch_json(url):
    """Получить JSON с указанного URL."""
    try:
        response = requests.get(url, timeout=REQUEST_TIMEOUT)
        response.raise_for_status()
        return response.json()
    except requests.exceptions.RequestException as e:
        print(f"[ОШИБКА] Не удалось получить данные с {url}: {e}")
        return None
    except json.JSONDecodeError as e:
        print(f"[ОШИБКА] Некорректный JSON с {url}: {e}")
        return None


def get_log_filename(device_name):
    """Имя файла лога для конкретного устройства по текущей дате."""
    today = datetime.now().strftime("%Y-%m-%d")
    return os.path.join(LOG_DIR, f"log_{device_name}_{today}.csv")


def ensure_log_dir():
    """Создать директорию для логов, если её нет."""
    if not os.path.exists(LOG_DIR):
        os.makedirs(LOG_DIR)


def log_header_if_needed(filepath):
    """Записать заголовок в файл, если он ещё не создан."""
    if not os.path.exists(filepath) or os.path.getsize(filepath) == 0:
        with open(filepath, "w", encoding="utf-8") as f:
            f.write("timestamp;date;time;c;t;h;a\n")


def write_log_entry(filepath, data, dt):
    """Записать одну строку в лог."""
    date_str = dt.get("date", "") if dt else ""
    time_str = dt.get("time", "") if dt else ""
    local_ts = datetime.now().strftime("%Y-%m-%d %H:%M:%S")

    c = data.get("c", "")
    t = data.get("t", "")
    h = data.get("h", "")
    a = data.get("a", "")

    line = f"{local_ts};{date_str};{time_str};{c};{t};{h};{a}\n"

    with open(filepath, "a", encoding="utf-8") as f:
        f.write(line)


def poll_device(dev):
    """Опрос одного устройства и запись в его лог."""
    data = fetch_json(dev["data_url"])
    dt = fetch_json(dev["datetime_url"])

    if data is None:
        print(f"[{datetime.now().strftime('%H:%M:%S')}] "
              f"[{dev['name']}] Данные не получены, пропуск записи.")
        return

    filepath = get_log_filename(dev["name"])
    log_header_if_needed(filepath)
    write_log_entry(filepath, data, dt)

    print(f"[{datetime.now().strftime('%H:%M:%S')}] "
          f"[{dev['name']}] Записано: {data} | {dt}")


def main():
    ensure_log_dir()
    print("Запуск сбора данных с устройств:")
    for dev in DEVICES:
        print(f"  - {dev['name']}: {dev['ip']}")
    print("Нажмите Ctrl+C для остановки.\n")

    try:
        while True:
            start_time = time.monotonic()

            for dev in DEVICES:
                poll_device(dev)

            # Ждём до следующего интервала с учётом времени выполнения
            elapsed = time.monotonic() - start_time
            sleep_time = max(0, LOG_INTERVAL - elapsed)
            time.sleep(sleep_time)

    except KeyboardInterrupt:
        print("\nОстановка по запросу пользователя.")


if __name__ == "__main__":
    main()