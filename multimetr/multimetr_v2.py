import sys
import traceback
import tkinter as tk
from tkinter import ttk, messagebox, filedialog
import serial
import serial.tools.list_ports
import matplotlib.pyplot as plt
from matplotlib.backends.backend_tkagg import FigureCanvasTkAgg, NavigationToolbar2Tk
from matplotlib.figure import Figure
import csv
import threading
import time
from datetime import datetime
from collections import deque

class ESP32Monitor:
    def __init__(self, root):
        self.root = root
        self.root.title("Монитор: Напряжение и Сопротивление")
        self.root.geometry("900x700")

        # Переменные данных
        self.serial_port = None
        self.is_reading = False
        self.thread = None
        self.is_logging = False
        
        # Полные данные для CSV
        self.data_time = []
        self.data_voltage = []
        self.data_resistance = []
        
        # Данные для графика
        self.max_points = 200
        self.plot_time = deque(maxlen=self.max_points)
        self.plot_voltage = deque(maxlen=self.max_points)
        self.plot_resistance = deque(maxlen=self.max_points)
        
        # Для масштабирования
        self.zoom_start = 0
        self.zoom_end = self.max_points

        self.setup_ui()
        self.refresh_ports()

    def setup_ui(self):
        # === Верхняя панель (COM порт) ===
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

        # === Графики ===
        self.graph_frame = tk.Frame(self.root)
        self.graph_frame.pack(side=tk.TOP, fill=tk.BOTH, expand=True)

        self.figure = Figure(figsize=(8, 6), dpi=100)
        
        # Два отдельных графика (подплота)
        self.ax_vol = self.figure.add_subplot(211)  # Верхний график
        self.ax_res = self.figure.add_subplot(212)  # Нижний график
        
        self.ax_vol.set_title("Напряжение (В)")
        self.ax_vol.set_ylabel("Вольт")
        self.ax_vol.grid(True, alpha=0.3)
        self.ax_vol.set_facecolor('#f5f5f5')
        
        self.ax_res.set_title("Сопротивление (Ом)")
        self.ax_res.set_ylabel("Ом")
        self.ax_res.set_xlabel("Время (отсчеты)")
        self.ax_res.grid(True, alpha=0.3)
        self.ax_res.set_facecolor('#f5f5f5')

        # Линии графиков
        self.line_vol, = self.ax_vol.plot([], [], 'b-', linewidth=1.5, label="Напряжение")
        self.line_res, = self.ax_res.plot([], [], 'r-', linewidth=1.5, label="Сопротивление")
        
        self.ax_vol.legend(loc="upper right", fontsize=8)
        self.ax_res.legend(loc="upper right", fontsize=8)

        self.figure.tight_layout()

        self.canvas = FigureCanvasTkAgg(self.figure, master=self.graph_frame)
        self.canvas.get_tk_widget().pack(fill=tk.BOTH, expand=True)

        # Панель инструментов matplotlib (масштаб, панорама, сохранение)
        self.toolbar = NavigationToolbar2Tk(self.canvas, self.graph_frame)
        self.toolbar.update()

        # === Ползунки навигации ===
        slider_frame = tk.Frame(self.root, pady=5)
        slider_frame.pack(side=tk.TOP, fill=tk.X)

        tk.Label(slider_frame, text="Навигация по данным:").pack(side=tk.LEFT, padx=10)
        
        self.slider = ttk.Scale(slider_frame, from_=0, to=100, orient=tk.HORIZONTAL, 
                                command=self.on_slider_change, length=400)
        self.slider.set(100)
        self.slider.pack(side=tk.LEFT, padx=10)
        
        self.btn_zoom_in = tk.Button(slider_frame, text="+ Zoom", command=self.zoom_in, width=8)
        self.btn_zoom_in.pack(side=tk.LEFT, padx=5)
        
        self.btn_zoom_out = tk.Button(slider_frame, text="- Zoom", command=self.zoom_out, width=8)
        self.btn_zoom_out.pack(side=tk.LEFT, padx=5)
        
        self.btn_reset_zoom = tk.Button(slider_frame, text="Сброс", command=self.reset_zoom, width=8)
        self.btn_reset_zoom.pack(side=tk.LEFT, padx=5)

        # === Нижняя панель (Управление) ===
        bottom_frame = tk.Frame(self.root, pady=10)
        bottom_frame.pack(side=tk.BOTTOM, fill=tk.X)

        self.btn_start = tk.Button(bottom_frame, text="Старт записи", command=self.toggle_logging, 
                                   state=tk.DISABLED, bg="#ccffcc")
        self.btn_start.pack(side=tk.LEFT, padx=20)

        self.btn_clear = tk.Button(bottom_frame, text="Очистить график", command=self.clear_graph, 
                                   bg="#ffdddd")
        self.btn_clear.pack(side=tk.LEFT, padx=20)

        self.btn_save = tk.Button(bottom_frame, text="Сохранить CSV", command=self.save_csv, 
                                  state=tk.DISABLED)
        self.btn_save.pack(side=tk.LEFT, padx=20)

        self.lbl_records = tk.Label(bottom_frame, text="Записей: 0")
        self.lbl_records.pack(side=tk.RIGHT, padx=20)
        
        self.lbl_values = tk.Label(bottom_frame, text="V: 0.00V | R: 0 Ом", fg="blue", font=("Arial", 10))
        self.lbl_values.pack(side=tk.RIGHT, padx=20)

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
            self.serial_port = serial.Serial(port, 9600, timeout=1)
            time.sleep(2)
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
                    line = self.serial_port.readline().decode('utf-8', errors='ignore').strip()
                    if ',' in line:
                        try:
                            parts = line.split(',')
                            voltage = float(parts[0])
                            resistance = float(parts[1])
                            
                            now = datetime.now().strftime("%H:%M:%S.%f")[:-3]
                            
                            if self.is_logging:
                                self.data_time.append(now)
                                self.data_voltage.append(voltage)
                                self.data_resistance.append(resistance)

                            self.plot_time.append(len(self.plot_time))
                            self.plot_voltage.append(voltage)
                            self.plot_resistance.append(resistance)
                            
                            self.root.after(0, self.update_stats, voltage, resistance)
                            
                        except ValueError:
                            continue
            except Exception as e:
                print(f"Ошибка чтения: {e}")
                break
            time.sleep(0.1)

    def update_stats(self, voltage, resistance):
        self.lbl_records.config(text=f"Записей: {len(self.data_voltage)}")
        self.lbl_values.config(text=f"V: {voltage:.2f}V | R: {resistance:.0f} Ом")
        self.update_graph()
        
        # Обновляем ползунок
        total = len(self.plot_voltage)
        if total > 0:
            self.slider.config(to=max(total, 1))
            self.slider.set(total)

    def update_graph(self):
        if len(self.plot_voltage) == 0:
            return
            
        # Применяем масштабирование
        start = max(0, len(self.plot_voltage) - self.zoom_end)
        end = len(self.plot_voltage)
        
        # Ограничиваем количество отображаемых точек
        display_count = min(self.zoom_end - self.zoom_start, len(self.plot_voltage))
        if display_count <= 0:
            display_count = len(self.plot_voltage)
        
        start_idx = max(0, len(self.plot_voltage) - display_count)
        
        voltage_data = list(self.plot_voltage)[start_idx:]
        resistance_data = list(self.plot_resistance)[start_idx:]
        time_data = list(range(len(voltage_data)))

        self.line_vol.set_data(time_data, voltage_data)
        self.line_res.set_data(time_data, resistance_data)
        
        # Автомасштаб по Y
        if voltage_data:
            self.ax_vol.set_xlim(0, max(len(voltage_data), 10))
            min_v = min(voltage_data) * 0.95
            max_v = max(voltage_data) * 1.05
            if min_v == max_v:
                min_v -= 0.1
                max_v += 0.1
            self.ax_vol.set_ylim(min_v, max_v)
            
        if resistance_data:
            self.ax_res.set_xlim(0, max(len(resistance_data), 10))
            min_r = min(resistance_data) * 0.95
            max_r = max(resistance_data) * 1.05
            if min_r == max_r:
                min_r -= 10
                max_r += 10
            self.ax_res.set_ylim(min_r, max_r)
        
        self.canvas.draw_idle()

    # === Функции масштабирования ===
    def on_slider_change(self, value):
        # Ползунок показывает, сколько точек отображать
        points_to_show = int(float(value))
        if points_to_show < 10:
            points_to_show = 10
        self.zoom_end = points_to_show
        self.update_graph()

    def zoom_in(self):
        current = self.zoom_end - self.zoom_start
        new_zoom = max(10, current // 2)
        self.zoom_end = new_zoom
        self.slider.set(new_zoom)
        self.update_graph()

    def zoom_out(self):
        current = self.zoom_end - self.zoom_start
        new_zoom = min(len(self.plot_voltage), current * 2)
        self.zoom_end = new_zoom
        self.slider.set(new_zoom)
        self.update_graph()

    def reset_zoom(self):
        self.zoom_end = self.max_points
        self.slider.set(self.max_points)
        self.update_graph()

    # === Очистка графика ===
    def clear_graph(self):
        if messagebox.askyesno("Подтверждение", "Очистить текущий график?"):
            self.plot_time.clear()
            self.plot_voltage.clear()
            self.plot_resistance.clear()
            self.line_vol.set_data([], [])
            self.line_res.set_data([], [])
            self.ax_vol.set_xlim(0, 10)
            self.ax_res.set_xlim(0, 10)
            self.ax_vol.set_ylim(0, 5)
            self.ax_res.set_ylim(0, 2000)
            self.canvas.draw()
            self.zoom_end = self.max_points
            self.slider.set(self.max_points)

    def toggle_logging(self):
        if not hasattr(self, 'is_logging'):
            self.is_logging = False
            
        if not self.is_logging:
            self.is_logging = True
            self.btn_start.config(text="Стоп запись", bg="#ffcccc")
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

        filename = filedialog.asksaveasfilename(defaultextension=".csv", 
                                                 filetypes=[("CSV files", "*.csv")])
        if filename:
            try:
                with open(filename, 'w', newline='', encoding='utf-8') as f:
                    writer = csv.writer(f)
                    writer.writerow(["Timestamp", "Voltage (V)", "Resistance (Ohm)"])
                    for i in range(len(self.data_time)):
                        writer.writerow([self.data_time[i], 
                                       f"{self.data_voltage[i]:.2f}", 
                                       f"{self.data_resistance[i]:.0f}"])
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