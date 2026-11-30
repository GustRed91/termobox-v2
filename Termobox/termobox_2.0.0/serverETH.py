#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Сервер для приёма статусов от ESP32 по Ethernet
Запуск: python server.py
ESP32 отправляет POST на http://<IP_СЕРВЕРА>:5000/data
"""

import os
import json
import logging
from datetime import datetime
from flask import Flask, request, jsonify

app = Flask(__name__)

# Настройка логирования
logging.basicConfig(
    level=logging.INFO,
    format='%(asctime)s [%(levelname)s] %(message)s',
    handlers=[
        logging.FileHandler('esp32_status.log', encoding='utf-8'),
        logging.StreamHandler()
    ]
)
logger = logging.getLogger(__name__)

# Хранилище последних статусов (в памяти)
device_status = {}

# Опционально: простой токен для авторизации (если нужно)
API_TOKEN = os.getenv("ESP32_API_TOKEN", "")  # задать через переменную окружения


def save_to_file(data: dict):
    """Сохраняет данные в JSON-файл с историей"""
    filename = f"history_{datetime.now().strftime('%Y%m%d')}.json"
    entry = {
        "received_at": datetime.now().isoformat(),
        "ip": request.remote_addr,
        "data": data
    }
    
    # Читаем существующий файл или создаём новый
    history = []
    if os.path.exists(filename):
        try:
            with open(filename, 'r', encoding='utf-8') as f:
                history = json.load(f)
        except:
            pass
    
    history.append(entry)
    
    # Храним последние 100 записей
    if len(history) > 100:
        history = history[-100:]
    
    with open(filename, 'w', encoding='utf-8') as f:
        json.dump(history, f, ensure_ascii=False, indent=2)


@app.route('/health', methods=['GET'])
def health():
    """Проверка работоспособности сервера"""
    return jsonify({"status": "ok", "timestamp": datetime.now().isoformat()})


@app.route('/data', methods=['POST'])
def receive_data():
    """Основной эндпоинт для приёма данных от ESP32"""
    
    # Опциональная проверка токена
    if API_TOKEN:
        token = request.headers.get('Authorization', '').replace('Bearer ', '')
        if token != API_TOKEN:
            logger.warning(f"Unauthorized attempt from {request.remote_addr}")
            return jsonify({"error": "Unauthorized"}), 401
    
    # Проверяем Content-Type
    if not request.is_json:
        logger.warning(f"Non-JSON request from {request.remote_addr}")
        return jsonify({"error": "Content-Type must be application/json"}), 400
    
    try:
        data = request.get_json()
        device_ip = data.get('ip', 'unknown')
        mac = data.get('mac', 'unknown')
        status = data.get('status', 'unknown')
        
        # Логируем в консоль и файл
        logger.info(f"✓ Received from {device_ip} (MAC: {mac}): {status}")
        logger.debug(f"Full payload: {json.dumps(data)}")
        
        # Обновляем статус устройства в памяти
        device_status[mac] = {
            **data,
            "last_seen": datetime.now().isoformat(),
            "server_ip": request.remote_addr
        }
        
        # Сохраняем в файл истории
        save_to_file(data)
        
        return jsonify({
            "status": "received",
            "timestamp": datetime.now().isoformat(),
            "device": mac
        }), 200
        
    except Exception as e:
        logger.error(f"Error processing request: {e}", exc_info=True)
        return jsonify({"error": "Internal server error"}), 500


@app.route('/devices', methods=['GET'])
def list_devices():
    """Просмотр последних статусов всех устройств"""
    return jsonify({
        "devices": list(device_status.values()),
        "count": len(device_status),
        "timestamp": datetime.now().isoformat()
    })


@app.route('/device/<mac>', methods=['GET'])
def get_device(mac: str):
    """Получить статус конкретного устройства по MAC"""
    if mac in device_status:
        return jsonify(device_status[mac])
    return jsonify({"error": "Device not found"}), 404


if __name__ == '__main__':
    # Запуск сервера на всех интерфейсах, порт 5000
    # Для продакшена используйте Gunicorn: gunicorn -w 4 -b 0.0.0.0:5000 server:app
    print("🚀 ESP32 Status Server starting on http://0.0.0.0:5000")
    print("📡 Endpoints:")
    print("   POST /data    - приём данных от ESP32")
    print("   GET  /devices - список устройств")
    print("   GET  /device/<mac> - статус устройства")
    print("   GET  /health  - проверка сервера")
    
    app.run(host='0.0.0.0', port=5000, debug=False, threaded=True)