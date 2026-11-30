import requests
import json
import time
from datetime import datetime

# --- НАСТРОЙКИ ---
IP_ADDRESS = "192.168.10.121"
URL_DATA = f"http://{IP_ADDRESS}/data"
URL_DATETIME = f"http://{IP_ADDRESS}/datetime"
LOG_FILE = "sensor_log.txt"
INTERVAL_SECONDS = 1  # Интервал опроса в секундах
TIMEOUT_SECONDS = 1   # Таймаут ожидания ответа от устройства

def fetch_json(url):
    """Получает JSON данные по URL. Возвращает словарь или None при ошибке."""
    try:
        response = requests.get(url, timeout=TIMEOUT_SECONDS)
        if response.status_code == 200:
            return response.json()
        else:
            print(f"Ошибка HTTP {response.status_code} для {url}")
            return None
    except requests.exceptions.RequestException as e:
        print(f"Ошибка сети для {url}: {e}")
        return None
    except json.JSONDecodeError as e:
        print(f"Ошибка парсинга JSON для {url}: {e}")
        return None

def format_log_entry(data_json, time_json):
    """Формирует строку для лога."""
    # Получаем время и дату с устройства, или ставим заглушку, если не удалось
    if time_json:
        dev_date = time_json.get("date", "N/A")
        dev_time = time_json.get("time", "N/A")
        timestamp_str = f"{dev_date} {dev_time}"
    else:
        # Если время с устройства не пришло, используем системное время скрипта
        now = datetime.now()
        timestamp_str = now.strftime("%d.%m.%Y %H:%M:%S") + " (sys)"

    # Получаем данные сенсоров
    if data_json:
        c = data_json.get("c", "N/A")
        t = data_json.get("t", "N/A")
        h = data_json.get("h", "N/A")
        a = data_json.get("a", "N/A")
        data_str = f"c={c}; t={t}; h={h}; a={a}"
    else:
        data_str = "Нет данных"

    # Итоговая строка лога
    return f"[{timestamp_str}] {data_str}\n"

def main():
    print(f"Запуск логгера. Данные сохраняются в {LOG_FILE}")
    print(f"Опрос устройства {IP_ADDRESS} каждые {INTERVAL_SECONDS} сек.")
    print("Нажмите Ctrl+C для остановки.\n")

    try:
        while True:
            # 1. Запрашиваем данные
            data_json = fetch_json(URL_DATA)
            time_json = fetch_json(URL_DATETIME)

            # 2. Формируем запись
            log_entry = format_log_entry(data_json, time_json)

            # 3. Вывод в консоль (для удобства мониторинга)
            print(log_entry.strip())

            # 4. Запись в файл (режим 'a' - добавление в конец)
            try:
                with open(LOG_FILE, "a", encoding="utf-8") as f:
                    f.write(log_entry)
            except IOError as e:
                print(f"Ошибка записи в файл: {e}")

            # 5. Пауза перед следующим опросом
            time.sleep(INTERVAL_SECONDS)

    except KeyboardInterrupt:
        print("\nОстановка программы пользователем.")

if __name__ == "__main__":
    main()