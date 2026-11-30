import sys
import traceback

# Перенаправляем все ошибки в файл debug.log
def exception_hook(exctype, value, tb):
    with open('debug.log', 'w', encoding='utf-8') as f:
        f.write(''.join(traceback.format_exception(exctype, value, tb)))
    sys.__excepthook__(exctype, value, tb)

sys.excepthook = exception_hook

import tkinter as tk
from tkinter import ttk, messagebox, filedialog
import serial
import serial.tools.list_ports
import matplotlib.pyplot as plt
from matplotlib.backends.backend_tkagg import FigureCanvasTkAgg
from matplotlib.figure import Figure
import csv
import threading
import time
from datetime import datetime
from collections import deque

class ESP32Monitor:
    def __init__(self, root):
        self.root = root
        self.root.title("ESP32 Монитор: Напряжение и Сопротивление")
        self.root.geometry("800x600")

        # Переменные данных
        self.serial_port = None
        self.is_reading = False
        self.thread = None
        self.data_time = []
        self.data_voltage = []
        self.data_resistance = []
        
        # Ограничение точек на графике (для производительности)
        self.max_points = 100 
        self.plot_time = deque(maxlen=self.max_points)
        self.plot_voltage = deque(maxlen=self.max_points)
        self.plot_resistance = deque(maxlen=self.max_points)

        self.setup_ui()
        self.refresh_ports()

    def setup_ui(self):
        # --- Верхняя панель (COM порт) ---
        top_frame = tk.Frame(self.root, pady=10)
        top_frame.pack(side=tk.TOP, fill=tk.X)

        tk.Label(top_frame, text="COM Порт:").pack(side=tk.LEFT, padx=5)
        self.port_combo = ttk.Combobox(top_frame, width=15, state="readonly")
        self.port_combo.pack(side=tk.LEFT, padx=5)

        tk.Button(top_frame, text="Обновить", command=self.refresh_ports).pack(side=tk.LEFT, padx=5)
        
        self.btn_connect = tk.Button(top_frame, text="Подключиться", command=self.toggle_connection, bg="#dddddd")
        self.btn_connect.pack(side=tk.LEFT, padx=20)

        self.lbl_status = tk.Label(top_frame, text="Статус: Отключено", fg="red")
        self.lbl_status.pack(side=tk.LEFT, padx=10)

        # --- График ---
        self.graph_frame = tk.Frame(self.root)
        self.graph_frame.pack(side=tk.TOP, fill=tk.BOTH, expand=True)

        self.figure = Figure(figsize=(5, 4), dpi=100)
        self.ax = self.figure.add_subplot(111)
        self.ax.set_title("Данные в реальном времени")
        self.ax.set_xlabel("Время (с)")
        self.ax.set_ylabel("Значение")
        self.ax.grid(True)
        
        # Линии графика
        self.line_vol, = self.ax.plot([], [], 'b-', label="Напряжение (В)")
        self.line_res, = self.ax.plot([], [], 'r-', label="Сопротивление (Ом)")
        self.ax.legend(loc="upper right")

        self.canvas = FigureCanvasTkAgg(self.figure, master=self.graph_frame)
        self.canvas.get_tk_widget().pack(fill=tk.BOTH, expand=True)

        # --- Нижняя панель (Управление) ---
        bottom_frame = tk.Frame(self.root, pady=10)
        bottom_frame.pack(side=tk.BOTTOM, fill=tk.X)

        self.btn_start = tk.Button(bottom_frame, text="Старт записи", command=self.toggle_logging, state=tk.DISABLED, bg="#ccffcc")
        self.btn_start.pack(side=tk.LEFT, padx=20)

        self.btn_save = tk.Button(bottom_frame, text="Сохранить CSV", command=self.save_csv, state=tk.DISABLED)
        self.btn_save.pack(side=tk.LEFT, padx=20)

        self.lbl_records = tk.Label(bottom_frame, text="Записей: 0")
        self.lbl_records.pack(side=tk.RIGHT, padx=20)

    def refresh_ports(self):
        ports = serial.tools.list_ports.comports()
        port_list = [port.device for port in ports]
        self.port_combo['values'] = port_list
        if port_list:
            self.port_combo.current(0)

    def toggle_connection(self):
        if self.serial_port and self.serial_port.is_open:
            self.disconnect()
        else:
            self.connect()

    def connect(self):
        port = self.port_combo.get()
        if not port:
            messagebox.showerror("Ошибка", "Выберите COM порт")
            return

        try:
            self.serial_port = serial.Serial(port, 115200, timeout=1)
            time.sleep(2) # Ждем перезагрузки ESP32
            self.is_reading = True
            self.thread = threading.Thread(target=self.read_serial, daemon=True)
            self.thread.start()
            
            self.btn_connect.config(text="Отключиться", bg="#ffcccc")
            self.lbl_status.config(text="Статус: Подключено", fg="green")
            self.btn_start.config(state=tk.NORMAL)
        except Exception as e:
            messagebox.showerror("Ошибка подключения", str(e))

    def disconnect(self):
        self.is_reading = False
        if self.thread:
            self.thread.join()
        if self.serial_port:
            self.serial_port.close()
        
        self.btn_connect.config(text="Подключиться", bg="#dddddd")
        self.lbl_status.config(text="Статус: Отключено", fg="red")
        self.btn_start.config(state=tk.DISABLED)
        self.btn_start.config(text="Старт записи")
        self.is_logging = False

    def read_serial(self):
        while self.is_reading:
            try:
                if self.serial_port.in_waiting > 0:
                    line = self.serial_port.readline().decode('utf-8').strip()
                    if ',' in line:
                        try:
                            parts = line.split(',')
                            voltage = float(parts[0])
                            resistance = float(parts[1])
                            
                            now = datetime.now().strftime("%H:%M:%S")
                            
                            # Добавляем в полные данные (для CSV)
                            self.data_time.append(now)
                            self.data_voltage.append(voltage)
                            self.data_resistance.append(resistance)

                            # Добавляем в данные для графика (ограничено)
                            self.plot_time.append(len(self.plot_time)) # Просто индекс для оси X
                            self.plot_voltage.append(voltage)
                            self.plot_resistance.append(resistance)
                            
                            # Обновляем счетчик в GUI (безопасно через after)
                            self.root.after(0, self.update_stats)
                            
                        except ValueError:
                            continue # Пропуск битых данных
            except Exception as e:
                print(f"Ошибка чтения: {e}")
                break
            time.sleep(0.1)

    def update_stats(self):
        self.lbl_records.config(text=f"Записей: {len(self.data_voltage)}")
        self.update_graph()

    def update_graph(self):
        # Обновляем данные линий
        self.line_vol.set_data(range(len(self.plot_voltage)), self.plot_voltage)
        self.line_res.set_data(range(len(self.plot_resistance)), self.plot_resistance)
        
        # Автомасштабирование осей
        if len(self.plot_voltage) > 0:
            self.ax.set_xlim(0, max(len(self.plot_voltage), 10))
            # Небольшой отступ по Y
            min_v = min(self.plot_voltage) * 0.9
            max_v = max(self.plot_voltage) * 1.1
            self.ax.set_ylim(min_v, max_v)
            
        self.canvas.draw_idle()

    def toggle_logging(self):
        if not hasattr(self, 'is_logging'):
            self.is_logging = False
            
        if not self.is_logging:
            self.is_logging = True
            self.btn_start.config(text="Стоп запись", bg="#ffcccc")
            # Очищаем старые данные при новом старте
            self.data_time.clear()
            self.data_voltage.clear()
            self.data_resistance.clear()
            self.lbl_records.config(text="Записей: 0")
        else:
            self.is_logging = False
            self.btn_start.config(text="Старт записи", bg="#ccffcc")
            self.btn_save.config(state=tk.NORMAL)

    def save_csv(self):
        if not self.data_voltage:
            messagebox.showwarning("Внимание", "Нет данных для сохранения")
            return

        filename = filedialog.asksaveasfilename(defaultextension=".csv", filetypes=[("CSV files", "*.csv")])
        if filename:
            try:
                with open(filename, 'w', newline='') as f:
                    writer = csv.writer(f)
                    writer.writerow(["Timestamp", "Voltage (V)", "Resistance (Ohm)"])
                    for i in range(len(self.data_time)):
                        writer.writerow([self.data_time[i], self.data_voltage[i], self.data_resistance[i]])
                messagebox.showinfo("Успех", f"Данные сохранены в {filename}")
            except Exception as e:
                messagebox.showerror("Ошибка", f"Не удалось сохранить файл: {e}")

    def on_closing(self):
        self.is_reading = False
        if self.serial_port and self.serial_port.is_open:
            self.serial_port.close()
        self.root.destroy()

if __name__ == "__main__":
    root = tk.Tk()
    app = ESP32Monitor(root)
    root.protocol("WM_DELETE_WINDOW", app.on_closing)
    root.mainloop()