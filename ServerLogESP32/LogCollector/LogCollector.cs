// Сборщик логов и управление термобоксами ESP32.
// Совместим с C# 5 / .NET Framework 4.0 (Windows 7 и новее).
// Сборка: build.bat (использует csc.exe, который уже есть в Windows).
//
// Работает с обеими прошивками:
//  - старой (запросы /data, /datetime, /pid);
//  - v2 (один запрос /status со всеми параметрами, плюс /control, /settime, /network).

using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.IO.Ports;
using System.Net;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;

[assembly: System.Reflection.AssemblyTitle("ESP32 Log Collector")]
[assembly: System.Reflection.AssemblyVersion("2.0.0.0")]

namespace LogCollector
{
    class Device
    {
        public string Name;
        public string Ip;
        public bool Enabled = true;

        // Состояние опроса (меняется только потоком сбора)
        public int Row = -1;
        public bool? IsV2;              // null — ещё не определили
        public int PollCount;
        public Dictionary<string, string> LegacyPid; // кэш KP/KI/KD для старой прошивки
        public bool RefreshPid = true;
    }

    class Settings
    {
        public int Interval = 10;      // секунд между опросами
        public int Timeout = 5;        // секунд на HTTP-запрос
        public string LogDir = "logs";
        public bool AutoStart = false;
        public string ComPort = "";
        public List<Device> Devices = new List<Device>();

        public static string FilePath
        {
            get { return Path.Combine(Application.StartupPath, "settings.ini"); }
        }

        public static Settings Load()
        {
            Settings s = new Settings();
            if (!File.Exists(FilePath))
            {
                s.Devices.Add(new Device { Name = "device1", Ip = "192.168.121.101" });
                s.Devices.Add(new Device { Name = "device2", Ip = "192.168.121.112" });
                return s;
            }
            foreach (string raw in File.ReadAllLines(FilePath, Encoding.UTF8))
            {
                string line = raw.Trim();
                if (line.Length == 0 || line.StartsWith("#")) continue;
                int eq = line.IndexOf('=');
                if (eq < 0) continue;
                string key = line.Substring(0, eq).Trim().ToLowerInvariant();
                string val = line.Substring(eq + 1).Trim();
                int n;
                switch (key)
                {
                    case "interval": if (int.TryParse(val, out n) && n > 0) s.Interval = n; break;
                    case "timeout": if (int.TryParse(val, out n) && n > 0) s.Timeout = n; break;
                    case "logdir": if (val.Length > 0) s.LogDir = val; break;
                    case "autostart": s.AutoStart = val == "1" || val.ToLowerInvariant() == "true"; break;
                    case "comport": s.ComPort = val; break;
                    case "device":
                        // device=имя;IP;1   (третье поле — включено, необязательно)
                        string[] p = val.Split(';');
                        if (p.Length >= 2 && p[0].Trim().Length > 0 && p[1].Trim().Length > 0)
                        {
                            Device d = new Device { Name = p[0].Trim(), Ip = p[1].Trim() };
                            if (p.Length >= 3) d.Enabled = p[2].Trim() != "0";
                            s.Devices.Add(d);
                        }
                        break;
                }
            }
            return s;
        }

        public void Save()
        {
            StringBuilder sb = new StringBuilder();
            sb.AppendLine("# Настройки сборщика логов");
            sb.AppendLine("interval=" + Interval);
            sb.AppendLine("timeout=" + Timeout);
            sb.AppendLine("logdir=" + LogDir);
            sb.AppendLine("autostart=" + (AutoStart ? "1" : "0"));
            sb.AppendLine("comport=" + ComPort);
            sb.AppendLine("# device=имя;IP;включено(1/0)");
            foreach (Device d in Devices)
                sb.AppendLine("device=" + d.Name + ";" + d.Ip + ";" + (d.Enabled ? "1" : "0"));
            File.WriteAllText(FilePath, sb.ToString(), new UTF8Encoding(false));
        }

        public string FullLogDir
        {
            get { return Path.IsPathRooted(LogDir) ? LogDir : Path.Combine(Application.StartupPath, LogDir); }
        }
    }

    static class Http
    {
        public static string Get(string url, int timeoutSec)
        {
            HttpWebRequest req = (HttpWebRequest)WebRequest.Create(url);
            req.Timeout = timeoutSec * 1000;
            req.ReadWriteTimeout = timeoutSec * 1000;
            req.KeepAlive = false;
            req.Proxy = null;
            try
            {
                using (HttpWebResponse resp = (HttpWebResponse)req.GetResponse())
                using (StreamReader r = new StreamReader(resp.GetResponseStream(), Encoding.UTF8))
                    return r.ReadToEnd();
            }
            catch (WebException e)
            {
                // Ответ с ошибкой (400 и т.п.) — вернуть текст ошибки от прибора
                if (e.Response != null)
                {
                    using (StreamReader r = new StreamReader(e.Response.GetResponseStream(), Encoding.UTF8))
                        throw new Exception(r.ReadToEnd().Trim());
                }
                throw;
            }
        }

        // Простой разбор плоского JSON вида {"c":35.00,"time":"12:00:00"}
        public static Dictionary<string, string> ParseJson(string json)
        {
            Dictionary<string, string> res = new Dictionary<string, string>();
            foreach (Match m in Regex.Matches(json, "\"(\\w+)\"\\s*:\\s*(\"([^\"]*)\"|[-+0-9.eE]+|true|false|null)"))
                res[m.Groups[1].Value] = m.Groups[3].Success ? m.Groups[3].Value : m.Groups[2].Value;
            return res;
        }
    }

    // Опрос устройств и запись CSV
    class Collector
    {
        // Колонки CSV. Первые семь — как у прежнего скрипта, остальные добавлены.
        public static readonly string[] CsvColumns =
            { "timestamp", "date", "time", "c", "t", "h", "a", "tb", "ta", "pid", "kp", "ki", "kd", "on" };

        readonly Settings settings;
        readonly Action<string> log;
        readonly Action<Device, string, Dictionary<string, string>> status;
        Thread thread;
        volatile bool running;
        readonly AutoResetEvent wake = new AutoResetEvent(false);

        // Строки, которые не удалось записать (файл открыт в Excel и т.п.)
        readonly Dictionary<string, List<Dictionary<string, string>>> pending = new Dictionary<string, List<Dictionary<string, string>>>();
        readonly HashSet<string> lockedReported = new HashSet<string>();
        readonly object fileLock = new object();

        public Collector(Settings s, Action<string> log, Action<Device, string, Dictionary<string, string>> status)
        {
            settings = s;
            this.log = log;
            this.status = status;
        }

        public bool Running { get { return running; } }

        public void Start()
        {
            if (running) return;
            running = true;
            Directory.CreateDirectory(settings.FullLogDir);
            thread = new Thread(Loop);
            thread.IsBackground = true;
            thread.Start();
        }

        public void Stop()
        {
            running = false;
            wake.Set();
            if (thread != null) thread.Join(30000);
            thread = null;
            FlushPending();
        }

        void Loop()
        {
            log("Сбор запущен. Интервал " + settings.Interval + " с, папка: " + settings.FullLogDir);
            while (running)
            {
                DateTime started = DateTime.Now;
                List<Thread> workers = new List<Thread>();
                foreach (Device d in settings.Devices)
                {
                    if (!d.Enabled) continue;
                    Device dev = d;
                    Thread t = new Thread(delegate() { Poll(dev); });
                    t.IsBackground = true;
                    t.Start();
                    workers.Add(t);
                }
                foreach (Thread t in workers) t.Join();
                FlushPending();

                int wait = settings.Interval * 1000 - (int)(DateTime.Now - started).TotalMilliseconds;
                if (wait > 0) wake.WaitOne(wait);
            }
            log("Сбор остановлен.");
        }

        string Fetch(Device dev, string path)
        {
            return Http.Get("http://" + dev.Ip + path, settings.Timeout);
        }

        // Один запрос с одной повторной попыткой
        string FetchRetry(Device dev, string path)
        {
            try { return Fetch(dev, path); }
            catch (Exception)
            {
                if (!running) throw;
                Thread.Sleep(1000);
                return Fetch(dev, path);
            }
        }

        Dictionary<string, string> ReadDevice(Device dev)
        {
            // Тип прошивки определяем при первом опросе и перепроверяем раз в 30 опросов
            if (dev.IsV2 == null || dev.PollCount % 30 == 0)
            {
                Dictionary<string, string> st = Http.ParseJson(FetchRetry(dev, "/status"));
                bool v2 = st.ContainsKey("c") && st.ContainsKey("fw");
                if (dev.IsV2 != v2)
                    log("[" + dev.Name + "] прошивка: " + (v2 ? "v2 (запрос /status)" : "старая (/data, /datetime, /pid)"));
                dev.IsV2 = v2;
                if (v2) return st;
            }
            else if (dev.IsV2 == true)
                return Http.ParseJson(FetchRetry(dev, "/status"));

            // Старая прошивка: три отдельных запроса
            Dictionary<string, string> data = Http.ParseJson(FetchRetry(dev, "/data"));
            try
            {
                foreach (KeyValuePair<string, string> kv in Http.ParseJson(FetchRetry(dev, "/datetime")))
                    data[kv.Key] = kv.Value;
            }
            catch (Exception e)
            {
                log("[" + dev.Name + "] ОШИБКА /datetime: " + e.Message);
            }
            if (dev.RefreshPid || dev.LegacyPid == null || dev.PollCount % 6 == 0)
            {
                try
                {
                    dev.LegacyPid = Http.ParseJson(FetchRetry(dev, "/pid"));
                    dev.RefreshPid = false;
                }
                catch (Exception e)
                {
                    log("[" + dev.Name + "] ОШИБКА /pid: " + e.Message);
                }
            }
            if (dev.LegacyPid != null)
                foreach (KeyValuePair<string, string> kv in dev.LegacyPid)
                    data[kv.Key] = kv.Value;
            data["fw"] = "старая";
            return data;
        }

        void Poll(Device dev)
        {
            Dictionary<string, string> data;
            try
            {
                data = ReadDevice(dev);
                if (!data.ContainsKey("c")) throw new Exception("прибор вернул пустой ответ");
            }
            catch (Exception e)
            {
                log("[" + dev.Name + "] ОШИБКА связи: " + e.Message);
                status(dev, "нет связи", null);
                return;
            }
            finally
            {
                dev.PollCount++;
            }

            DateTime now = DateTime.Now;
            data["timestamp"] = now.ToString("yyyy-MM-dd HH:mm:ss", CultureInfo.InvariantCulture);
            string file = Path.Combine(settings.FullLogDir,
                "log_" + dev.Name + "_" + now.ToString("yyyy-MM-dd", CultureInfo.InvariantCulture) + ".csv");
            lock (fileLock)
            {
                List<Dictionary<string, string>> list;
                if (!pending.TryGetValue(file, out list))
                {
                    list = new List<Dictionary<string, string>>();
                    pending[file] = list;
                }
                list.Add(data);
                if (list.Count > 100000) list.RemoveAt(0);
            }
            FlushPending();
            status(dev, "OK " + now.ToString("HH:mm:ss"), data);
        }

        static string Get(Dictionary<string, string> d, string key)
        {
            string v;
            return d.TryGetValue(key, out v) ? v : "";
        }

        // Пишет накопленные строки. Если файл занят — строки остаются в памяти
        // и будут дописаны, когда файл освободится (например, закроют Excel).
        void FlushPending()
        {
            lock (fileLock)
            {
                foreach (string file in new List<string>(pending.Keys))
                {
                    List<Dictionary<string, string>> rows = pending[file];
                    if (rows.Count == 0) { pending.Remove(file); continue; }
                    try
                    {
                        using (FileStream fs = new FileStream(file, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.ReadWrite))
                        {
                            char sep;
                            string[] cols = ReadHeader(fs, out sep);
                            fs.Seek(0, SeekOrigin.End);
                            StringBuilder sb = new StringBuilder();
                            if (cols == null)
                            {
                                cols = CsvColumns;
                                sb.Append(string.Join(sep.ToString(), cols)).Append('\n');
                            }
                            foreach (Dictionary<string, string> r in rows)
                            {
                                for (int i = 0; i < cols.Length; i++)
                                {
                                    if (i > 0) sb.Append(sep);
                                    sb.Append(Get(r, cols[i]));
                                }
                                sb.Append('\n');
                            }
                            byte[] bytes = new UTF8Encoding(false).GetBytes(sb.ToString());
                            fs.Write(bytes, 0, bytes.Length);
                        }
                        if (lockedReported.Remove(file))
                            log("Файл снова доступен, дописано строк: " + rows.Count + " (" + Path.GetFileName(file) + ")");
                        pending.Remove(file);
                    }
                    catch (IOException e)
                    {
                        if (lockedReported.Add(file))
                            log("Файл занят (открыт в Excel?): " + Path.GetFileName(file) +
                                ". Данные копятся в памяти и допишутся позже. " + e.Message);
                    }
                    catch (Exception e)
                    {
                        if (lockedReported.Add(file))
                            log("ОШИБКА записи файла " + Path.GetFileName(file) + ": " + e.Message);
                    }
                }
            }
        }

        // Колонки и разделитель из заголовка существующего файла (null — файл пустой).
        // Новые файлы пишутся через запятую, старые (через ";") — в своём формате.
        static string[] ReadHeader(FileStream fs, out char sep)
        {
            sep = ',';
            if (fs.Length == 0) return null;
            fs.Seek(0, SeekOrigin.Begin);
            StringBuilder sb = new StringBuilder();
            int b;
            while ((b = fs.ReadByte()) >= 0 && b != '\n' && sb.Length < 1000)
                if (b != '\r' && b != 0xEF && b != 0xBB && b != 0xBF) sb.Append((char)b);
            string header = sb.ToString();
            if (header.IndexOf(';') >= 0) sep = ';';
            string[] cols = header.Split(sep);
            return cols.Length > 1 ? cols : CsvColumns;
        }
    }

    class MainForm : Form
    {
        // Столбцы с параметрами прибора: ключ JSON, заголовок
        static readonly string[,] ValueColumns =
        {
            { "date", "Дата прибора" }, { "time", "Время прибора" },
            { "c", "Уставка, °C" }, { "t", "T камеры, °C" }, { "h", "T ТЭНа, °C" }, { "a", "Ошибка, °C" },
            { "tb", "T корпуса, °C" }, { "ta", "T окруж., °C" }, { "pid", "Выход ПИД (0-255)" },
            { "kp", "KP" }, { "ki", "KI" }, { "kd", "KD" }, { "on", "Регулирование" },
            { "fault", "Отказов датчика камеры" }, { "up", "Работает" }, { "ip", "IP прибора" }, { "mac", "MAC" }, { "fw", "Прошивка" },
        };
        const int ColEnabled = 0, ColName = 1, ColIp = 2, ColState = 3, ColFirstValue = 4;

        Settings settings;
        Collector collector;
        DataGridView grid;
        NumericUpDown numInterval, numTimeout;
        TextBox txtDir, txtLog;
        CheckBox chkAuto;
        Button btnStart, btnStop, btnOpen, btnBrowse;
        NotifyIcon tray;

        // Управление
        TextBox txtNote;
        Label lblSelected;
        TextBox txtSet, txtKp, txtKi, txtKd, txtNetIp, txtNetGw, txtNetMask;

        // USB
        ComboBox cmbPort;
        Button btnConnect;
        TextBox txtTerm, txtCmd, txtUsbIp, txtUsbGw, txtUsbMask;
        SerialPort port;

        public MainForm()
        {
            settings = Settings.Load();
            Text = "Термобоксы ESP32: сбор логов и управление";
            Size = new Size(1100, 720);
            MinimumSize = new Size(800, 560);
            Font = new Font("Segoe UI", 9f);
            StartPosition = FormStartPosition.CenterScreen;
            Icon = SystemIcons.Application;

            TabControl tabs = new TabControl { Dock = DockStyle.Fill };
            TabPage tabMain = new TabPage("Сбор и управление по сети");
            TabPage tabUsb = new TabPage("USB (COM-порт): IP, время, команды");
            tabs.TabPages.Add(tabMain);
            tabs.TabPages.Add(tabUsb);
            Controls.Add(tabs);

            BuildMainTab(tabMain);
            BuildUsbTab(tabUsb);

            tray = new NotifyIcon { Icon = SystemIcons.Application, Text = "Сборщик логов ESP32", Visible = false };
            tray.DoubleClick += delegate { Show(); WindowState = FormWindowState.Normal; tray.Visible = false; };
            Resize += delegate
            {
                if (WindowState == FormWindowState.Minimized && collector != null && collector.Running)
                {
                    Hide();
                    tray.Visible = true;
                    tray.ShowBalloonTip(2000, "Сборщик логов", "Сбор продолжается. Двойной щелчок — открыть окно.", ToolTipIcon.Info);
                }
            };

            Shown += delegate
            {
                AddLog("Настройки: " + Settings.FilePath);
                if (settings.AutoStart) StartCollect();
            };
            FormClosing += OnClosing;
        }

        // ==================== Вкладка «Сбор и управление» ====================

        void BuildMainTab(TabPage page)
        {
            grid = new DataGridView();
            grid.Dock = DockStyle.Fill;
            grid.AllowUserToAddRows = true;
            grid.AllowUserToDeleteRows = true;
            grid.RowHeadersWidth = 24;
            grid.SelectionMode = DataGridViewSelectionMode.FullRowSelect;
            grid.MultiSelect = false;
            // Все столбцы делят ширину окна; заголовки повёрнуты вертикально (см. PaintVerticalHeader)
            grid.AutoSizeColumnsMode = DataGridViewAutoSizeColumnsMode.Fill;
            grid.ColumnHeadersHeightSizeMode = DataGridViewColumnHeadersHeightSizeMode.DisableResizing;
            grid.Columns.Add(new DataGridViewCheckBoxColumn { HeaderText = "Вкл", FillWeight = 40, MinimumWidth = 24 });
            grid.Columns.Add("cfgname", "Имя (в имени файла)");
            grid.Columns.Add("cfgip", "IP-адрес");
            grid.Columns.Add("cfgstate", "Связь");
            grid.Columns[ColName].FillWeight = 110;
            grid.Columns[ColIp].FillWeight = 130;
            grid.Columns[ColState].FillWeight = 120;
            grid.Columns[ColState].ReadOnly = true;
            for (int i = 0; i < ValueColumns.GetLength(0); i++)
            {
                int idx = grid.Columns.Add(ValueColumns[i, 0], ValueColumns[i, 1]);
                grid.Columns[idx].ReadOnly = true;
                grid.Columns[idx].FillWeight = 60;
                grid.Columns[idx].DefaultCellStyle.BackColor = Color.FromArgb(248, 248, 248);
            }
            grid.Columns["date"].FillWeight = 115;
            grid.Columns["time"].FillWeight = 95;
            grid.Columns["kp"].FillWeight = 70;
            grid.Columns["fw"].FillWeight = 75;
            grid.Columns["on"].FillWeight = 55;
            grid.Columns["up"].FillWeight = 75;
            grid.Columns["mac"].FillWeight = 140;
            grid.Columns["ip"].FillWeight = 120;
            foreach (DataGridViewColumn c in grid.Columns)
            {
                c.MinimumWidth = Math.Max(c.MinimumWidth, 24);
                c.SortMode = DataGridViewColumnSortMode.NotSortable;
            }
            int headerHeight = 40;
            foreach (DataGridViewColumn c in grid.Columns)
                headerHeight = Math.Max(headerHeight, TextRenderer.MeasureText(c.HeaderText, grid.ColumnHeadersDefaultCellStyle.Font ?? Font).Width + 12);
            grid.ColumnHeadersHeight = Math.Min(headerHeight, 160);
            grid.CellPainting += PaintVerticalHeader;
            foreach (Device d in settings.Devices)
                grid.Rows.Add(d.Enabled, d.Name, d.Ip, "");
            grid.SelectionChanged += delegate { OnSelectDevice(); };

            GroupBox gbDev = new GroupBox { Text = "Устройства (добавить — пустая строка внизу, удалить — выделить и Del)", Dock = DockStyle.Fill, Padding = new Padding(6) };
            gbDev.Controls.Add(grid);

            FlowLayoutPanel opts = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 34, Padding = new Padding(4) };
            numInterval = new NumericUpDown { Minimum = 1, Maximum = 86400, Value = Math.Min(settings.Interval, 86400), Width = 60 };
            numTimeout = new NumericUpDown { Minimum = 1, Maximum = 60, Value = Math.Min(settings.Timeout, 60), Width = 45 };
            txtDir = new TextBox { Text = settings.LogDir, Width = 220 };
            btnBrowse = new Button { Text = "...", Width = 30 };
            btnBrowse.Click += delegate
            {
                using (FolderBrowserDialog fb = new FolderBrowserDialog())
                {
                    fb.SelectedPath = settings.FullLogDir;
                    if (fb.ShowDialog(this) == DialogResult.OK) txtDir.Text = fb.SelectedPath;
                }
            };
            chkAuto = new CheckBox { Text = "Начинать сбор при открытии", Checked = settings.AutoStart, AutoSize = true, Padding = new Padding(0, 3, 0, 0) };
            btnStart = new Button { Text = "▶ Старт", Width = 80, Height = 25 };
            btnStop = new Button { Text = "■ Стоп", Width = 80, Height = 25, Enabled = false };
            btnOpen = new Button { Text = "Папка логов", Width = 95, Height = 25 };
            btnStart.Click += delegate { StartCollect(); };
            btnStop.Click += delegate { StopCollect(); };
            btnOpen.Click += delegate
            {
                ApplySettings();
                Directory.CreateDirectory(settings.FullLogDir);
                System.Diagnostics.Process.Start("explorer.exe", "\"" + settings.FullLogDir + "\"");
            };
            opts.Controls.AddRange(new Control[] { btnStart, btnStop, btnOpen,
                Lbl("Интервал, с:"), numInterval, Lbl("Таймаут, с:"), numTimeout,
                Lbl("Папка логов:"), txtDir, btnBrowse, chkAuto });

            txtLog = new TextBox { Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical, Dock = DockStyle.Fill, Font = new Font("Consolas", 9f), BackColor = Color.White };
            GroupBox gbLog = new GroupBox { Text = "Журнал", Dock = DockStyle.Fill, Padding = new Padding(6) };
            gbLog.Controls.Add(txtLog);

            GroupBox gbCtl = new GroupBox { Text = "Управление выбранным боксом по сети", Dock = DockStyle.Fill, Padding = new Padding(6) };
            gbCtl.Controls.Add(BuildControlPanel());

            SplitContainer bottom = new SplitContainer { Dock = DockStyle.Fill, Orientation = Orientation.Vertical };
            bottom.Panel1.Controls.Add(gbCtl);
            bottom.Panel2.Controls.Add(gbLog);

            SplitContainer split = new SplitContainer { Dock = DockStyle.Fill, Orientation = Orientation.Horizontal };
            split.Panel1.Controls.Add(gbDev);
            split.Panel2.Controls.Add(bottom);

            // Комментарии по ходу эксперимента
            FlowLayoutPanel noteRow = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 34, Padding = new Padding(4) };
            txtNote = new TextBox { Width = 640 };
            txtNote.KeyDown += delegate(object s, KeyEventArgs e)
            {
                if (e.KeyCode == Keys.Enter) { AddNote(); e.SuppressKeyPress = true; }
            };
            noteRow.Controls.AddRange(new Control[] { Lbl("Комментарий:"), txtNote,
                Btn("Записать", 80, delegate { AddNote(); }), Lbl("(Enter — записать)") });

            page.Controls.Add(split);
            page.Controls.Add(noteRow);
            page.Controls.Add(opts);
            Load += delegate
            {
                split.SplitterDistance = Math.Max(220, split.Height * 45 / 100);
                bottom.SplitterDistance = Math.Min(680, bottom.Width * 6 / 10);
            };
        }

        Control BuildControlPanel()
        {
            TableLayoutPanel t = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, AutoScroll = true };
            lblSelected = new Label { Text = "Выберите бокс в таблице", AutoSize = true, Font = new Font(Font, FontStyle.Bold), Padding = new Padding(0, 2, 0, 4) };
            t.Controls.Add(lblSelected);

            txtSet = new TextBox { Width = 60 };
            Button bSet = Btn("Установить уставку", 140, delegate
            {
                double v;
                if (!TryNum(txtSet.Text, out v) || v < -20 || v > 50) { Warn("Уставка должна быть числом от -20 до 50 °C."); return; }
                Command("/setpoint?value=" + Num(v), "Уставка " + Num(v) + " °C", true);
            });
            t.Controls.Add(Row(Lbl("Уставка, °C:"), txtSet, bSet, Lbl("(от -20 до 50)")));

            txtKp = new TextBox { Width = 55 };
            txtKi = new TextBox { Width = 55 };
            txtKd = new TextBox { Width = 55 };
            Button bPid = Btn("Установить ПИД", 120, delegate
            {
                double kp, ki, kd;
                if (!TryNum(txtKp.Text, out kp) || !TryNum(txtKi.Text, out ki) || !TryNum(txtKd.Text, out kd))
                { Warn("Введите все три коэффициента KP, KI, KD числами (например 100, 0.4, 0)."); return; }
                Command("/pid?kp=" + Num(kp) + "&ki=" + Num(ki) + "&kd=" + Num(kd), "ПИД KP=" + Num(kp) + " KI=" + Num(ki) + " KD=" + Num(kd), true);
            });
            t.Controls.Add(Row(Lbl("KP:"), txtKp, Lbl("KI:"), txtKi, Lbl("KD:"), txtKd, bPid));

            t.Controls.Add(Row(
                Btn("Регулирование ВКЛ", 145, delegate { CommandV2("/control?on=1", "Регулирование ВКЛ"); }),
                Btn("Регулирование ВЫКЛ", 150, delegate { CommandV2("/control?on=0", "Регулирование ВЫКЛ (ТЭН выключен)"); }),
                Btn("Время = ПК (этот бокс)", 150, delegate
                {
                    CommandV2("/settime?dt=" + DateTime.Now.ToString("yyyy-MM-dd'T'HH:mm:ss", CultureInfo.InvariantCulture), "Синхронизация часов");
                }),
                Btn("Время = ПК (все боксы)", 150, delegate { SyncAllClocks(); })));

            txtNetIp = new TextBox { Width = 105 };
            txtNetGw = new TextBox { Width = 105 };
            txtNetMask = new TextBox { Width = 105, Text = "255.255.255.0" };
            Button bNet = Btn("Сменить IP", 90, delegate { ChangeIpOverNetwork(); });
            t.Controls.Add(Row(Lbl("Новый IP:"), txtNetIp, Lbl("шлюз:"), txtNetGw, Lbl("маска:"), txtNetMask, bNet));

            t.Controls.Add(Row(
                Btn("Перезапуск Ethernet", 130, delegate
                {
                    if (Confirm("Перезапустить сетевой модуль W5500 на выбранном боксе?"))
                        Command("/reset_w5500", "Перезапуск W5500", false);
                }),
                Btn("Перезагрузка платы", 130, delegate
                {
                    if (Confirm("Перезагрузить ESP32 на выбранном боксе?"))
                        Command("/reset_esp32", "Перезагрузка ESP32", false);
                }),
                Btn("Файлы на SD-карте", 130, delegate { Command("/logs", "Список файлов на SD", false); })));

            t.Controls.Add(new Label
            {
                AutoSize = true,
                MaximumSize = new Size(600, 0),
                ForeColor = Color.DimGray,
                Text = "Регулирование ВКЛ/ВЫКЛ, время и смена IP по сети работают только с прошивкой v2 " +
                       "(столбец «Прошивка»). Со старой прошивкой работают уставка, ПИД, перезапуски и список файлов."
            });
            return t;
        }

        // Текст заголовка столбца снизу вверх, чтобы узкие столбцы помещались в окно
        static void PaintVerticalHeader(object sender, DataGridViewCellPaintingEventArgs e)
        {
            if (e.RowIndex != -1 || e.ColumnIndex < 0) return;
            e.PaintBackground(e.CellBounds, true);
            string text = Convert.ToString(e.FormattedValue);
            using (StringFormat sf = new StringFormat())
            using (SolidBrush br = new SolidBrush(e.CellStyle.ForeColor))
            {
                sf.Alignment = StringAlignment.Near;
                sf.LineAlignment = StringAlignment.Center;
                sf.FormatFlags = StringFormatFlags.NoWrap;
                sf.Trimming = StringTrimming.EllipsisCharacter;
                System.Drawing.Drawing2D.GraphicsState st = e.Graphics.Save();
                e.Graphics.TranslateTransform(e.CellBounds.Left, e.CellBounds.Bottom);
                e.Graphics.RotateTransform(-90);
                e.Graphics.DrawString(text, e.CellStyle.Font, br, new RectangleF(6, 0, e.CellBounds.Height - 10, e.CellBounds.Width), sf);
                e.Graphics.Restore(st);
            }
            e.Handled = true;
        }

        Device SelectedDevice()
        {
            if (grid.CurrentRow == null || grid.CurrentRow.IsNewRow) return null;
            string name = Convert.ToString(grid.CurrentRow.Cells[ColName].Value).Trim();
            string ip = Convert.ToString(grid.CurrentRow.Cells[ColIp].Value).Trim();
            if (ip.Length == 0) return null;
            foreach (Device d in settings.Devices)
                if (d.Ip == ip && d.Name == name) return d;
            return new Device { Name = name.Length > 0 ? name : ip, Ip = ip, Row = grid.CurrentRow.Index };
        }

        void OnSelectDevice()
        {
            Device d = SelectedDevice();
            if (d == null) { lblSelected.Text = "Выберите бокс в таблице"; return; }
            lblSelected.Text = "Бокс: " + d.Name + "  (" + d.Ip + ")";
            DataGridViewRow r = grid.CurrentRow;
            txtSet.Text = Cell(r, "c");
            txtKp.Text = Cell(r, "kp");
            txtKi.Text = Cell(r, "ki");
            txtKd.Text = Cell(r, "kd");
            txtNetIp.Text = d.Ip.Split(':')[0];
            if (txtNetGw.Text.Length == 0)
            {
                string[] p = txtNetIp.Text.Split('.');
                if (p.Length == 4) txtNetGw.Text = p[0] + "." + p[1] + "." + p[2] + ".1";
            }
        }

        static string Cell(DataGridViewRow r, string col)
        {
            if (!r.DataGridView.Columns.Contains(col)) return "";
            return Convert.ToString(r.Cells[col].Value);
        }

        void CommandV2(string path, string what)
        {
            Device d = SelectedDevice();
            if (d != null && d.IsV2 == false)
            {
                Warn("Эта команда есть только в прошивке v2. Прошейте бокс прошивкой из папки Termobox_v2.");
                return;
            }
            Command(path, what, true);
        }

        // Выполняет HTTP-команду в фоне, результат пишет в журнал
        void Command(string path, string what, bool refreshAfter)
        {
            Device d = SelectedDevice();
            if (d == null) { Warn("Выберите бокс в таблице."); return; }
            int timeout = (int)numTimeout.Value;
            AddLog("[" + d.Name + "] " + what + "...");
            Thread th = new Thread(delegate()
            {
                try
                {
                    string res = Http.Get("http://" + d.Ip + path, timeout);
                    AddLog("[" + d.Name + "] " + what + ": " + (res.Trim().Length > 0 ? res.Trim() : "OK"));
                    if (path.StartsWith("/pid")) d.RefreshPid = true;
                }
                catch (Exception e)
                {
                    AddLog("[" + d.Name + "] " + what + ": ОШИБКА " + e.Message);
                }
            });
            th.IsBackground = true;
            th.Start();
        }

        // Ставит время ПК на всех боксах из таблицы (с галочкой «Вкл»)
        void SyncAllClocks()
        {
            grid.EndEdit();
            List<Device> list = new List<Device>();
            foreach (DataGridViewRow r in grid.Rows)
            {
                if (r.IsNewRow) continue;
                string name = Convert.ToString(r.Cells[ColName].Value).Trim();
                string ip = Convert.ToString(r.Cells[ColIp].Value).Trim();
                bool en = r.Cells[ColEnabled].Value is bool ? (bool)r.Cells[ColEnabled].Value : true;
                if (ip.Length == 0 || !en) continue;
                list.Add(new Device { Name = name.Length > 0 ? name : ip, Ip = ip });
            }
            if (list.Count == 0) { Warn("В таблице нет включённых боксов."); return; }
            int timeout = (int)numTimeout.Value;
            AddLog("Синхронизация часов на всех боксах (" + list.Count + ")...");
            foreach (Device d in list)
            {
                Device dev = d;
                Thread th = new Thread(delegate()
                {
                    // время берём в момент отправки, чтобы задержки не копились
                    string dt = DateTime.Now.ToString("yyyy-MM-dd'T'HH:mm:ss", CultureInfo.InvariantCulture);
                    try
                    {
                        string res = Http.Get("http://" + dev.Ip + "/settime?dt=" + dt, timeout);
                        AddLog("[" + dev.Name + "] Синхронизация часов: " + (res.Trim().Length > 0 ? res.Trim() : "OK"));
                    }
                    catch (Exception e)
                    {
                        AddLog("[" + dev.Name + "] Синхронизация часов: ОШИБКА " + e.Message + " (нужна прошивка v2 и связь)");
                    }
                });
                th.IsBackground = true;
                th.Start();
            }
        }

        void ChangeIpOverNetwork()
        {
            Device d = SelectedDevice();
            if (d == null) { Warn("Выберите бокс в таблице."); return; }
            IPAddress a, g, m;
            if (!IPAddress.TryParse(txtNetIp.Text.Trim(), out a) || !IPAddress.TryParse(txtNetGw.Text.Trim(), out g) ||
                !IPAddress.TryParse(txtNetMask.Text.Trim(), out m))
            { Warn("Проверьте IP, шлюз и маску (формат 192.168.121.101)."); return; }
            if (!Confirm("Бокс " + d.Name + " получит IP " + a + " и перезагрузится.\n" +
                         "Если ошибиться с адресом, бокс пропадёт из сети, и исправлять придётся по USB.\nПродолжить?"))
                return;
            CommandV2("/network?ip=" + a + "&gw=" + g + "&mask=" + m, "Смена IP на " + a);
            AddLog("После перезагрузки бокса впишите новый IP в таблицу.");
        }

        // ==================== Вкладка USB ====================

        void BuildUsbTab(TabPage page)
        {
            FlowLayoutPanel top = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 34, Padding = new Padding(4) };
            cmbPort = new ComboBox { Width = 90, DropDownStyle = ComboBoxStyle.DropDownList };
            Button bRefresh = Btn("Обновить", 75, delegate { RefreshPorts(); });
            btnConnect = Btn("Подключить", 95, delegate { ToggleSerial(); });
            top.Controls.AddRange(new Control[] { Lbl("Порт:"), cmbPort, bRefresh, btnConnect, Lbl("Скорость 115200. Бокс подключается USB-кабелем к ПК.") });

            FlowLayoutPanel quick = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 34, Padding = new Padding(4) };
            quick.Controls.AddRange(new Control[] {
                Btn("Статус", 70, delegate { SendSerial("status"); }),
                Btn("Справка", 70, delegate { SendSerial("help"); }),
                Btn("Регул. ВКЛ", 80, delegate { SendSerial("on"); }),
                Btn("Регул. ВЫКЛ", 85, delegate { SendSerial("off"); }),
                Btn("Время = ПК", 85, delegate { SendSerial("time " + DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss", CultureInfo.InvariantCulture)); }),
                Btn("Очистить", 70, delegate { txtTerm.Clear(); }),
            });

            FlowLayoutPanel ipRow = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 34, Padding = new Padding(4) };
            txtUsbIp = new TextBox { Width = 105 };
            txtUsbGw = new TextBox { Width = 105 };
            txtUsbMask = new TextBox { Width = 105, Text = "255.255.255.0" };
            ipRow.Controls.AddRange(new Control[] { Lbl("Новый IP:"), txtUsbIp, Lbl("шлюз:"), txtUsbGw, Lbl("маска:"), txtUsbMask,
                Btn("Записать IP в бокс", 130, delegate
                {
                    IPAddress a, g, m;
                    if (!IPAddress.TryParse(txtUsbIp.Text.Trim(), out a) || !IPAddress.TryParse(txtUsbGw.Text.Trim(), out g) ||
                        !IPAddress.TryParse(txtUsbMask.Text.Trim(), out m))
                    { Warn("Проверьте IP, шлюз и маску (формат 192.168.121.101)."); return; }
                    SendSerial("ip " + a + " " + g + " " + m);
                }),
                Lbl("(нужна прошивка v2)") });
            txtUsbIp.TextChanged += delegate
            {
                string[] p = txtUsbIp.Text.Split('.');
                if (p.Length == 4 && txtUsbGw.Text.Length == 0) txtUsbGw.Text = p[0] + "." + p[1] + "." + p[2] + ".1";
            };

            FlowLayoutPanel cmdRow = new FlowLayoutPanel { Dock = DockStyle.Bottom, Height = 34, Padding = new Padding(4) };
            txtCmd = new TextBox { Width = 400 };
            txtCmd.KeyDown += delegate(object s, KeyEventArgs e)
            {
                if (e.KeyCode == Keys.Enter) { SendSerial(txtCmd.Text); txtCmd.Clear(); e.SuppressKeyPress = true; }
            };
            cmdRow.Controls.AddRange(new Control[] { Lbl("Команда:"), txtCmd, Btn("Отправить", 80, delegate { SendSerial(txtCmd.Text); txtCmd.Clear(); }),
                Lbl("например: set 1.5   pid 100 0.4 0   status") });

            txtTerm = new TextBox { Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Both, WordWrap = false, Dock = DockStyle.Fill, Font = new Font("Consolas", 9f), BackColor = Color.White };

            page.Controls.Add(txtTerm);
            page.Controls.Add(cmdRow);
            page.Controls.Add(ipRow);
            page.Controls.Add(quick);
            page.Controls.Add(top);
            RefreshPorts();
        }

        void RefreshPorts()
        {
            string cur = cmbPort.SelectedItem as string ?? settings.ComPort;
            cmbPort.Items.Clear();
            string[] names = SerialPort.GetPortNames();
            Array.Sort(names);
            foreach (string n in names) if (!cmbPort.Items.Contains(n)) cmbPort.Items.Add(n);
            if (cur != null && cmbPort.Items.Contains(cur)) cmbPort.SelectedItem = cur;
            else if (cmbPort.Items.Count > 0) cmbPort.SelectedIndex = cmbPort.Items.Count - 1;
        }

        void ToggleSerial()
        {
            if (port != null && port.IsOpen)
            {
                CloseSerial();
                return;
            }
            string name = cmbPort.SelectedItem as string;
            if (name == null) { Warn("COM-порт не найден. Подключите бокс USB-кабелем и нажмите «Обновить»."); return; }
            try
            {
                port = new SerialPort(name, 115200);
                port.Encoding = Encoding.UTF8;
                port.NewLine = "\n";
                port.DtrEnable = false;   // не дёргать DTR/RTS, чтобы не перезагружать плату
                port.RtsEnable = false;
                port.DataReceived += delegate
                {
                    try
                    {
                        string s = port.ReadExisting();
                        AppendTerm(s);
                    }
                    catch (Exception) { }
                };
                port.Open();
                btnConnect.Text = "Отключить";
                settings.ComPort = name;
                AppendTerm("--- подключено к " + name + " ---\n");
                SendSerial("status");
            }
            catch (Exception e)
            {
                port = null;
                Warn("Не удалось открыть " + name + ": " + e.Message + "\nЗакройте Arduino IDE / монитор порта, если он открыт.");
            }
        }

        void CloseSerial()
        {
            try { if (port != null) port.Close(); } catch (Exception) { }
            port = null;
            btnConnect.Text = "Подключить";
            AppendTerm("--- отключено ---\n");
        }

        void SendSerial(string cmd)
        {
            cmd = cmd.Trim();
            if (cmd.Length == 0) return;
            if (port == null || !port.IsOpen) { Warn("Сначала подключитесь к COM-порту."); return; }
            try
            {
                port.Write(cmd + "\n");
                AppendTerm("> " + cmd + "\n");
            }
            catch (Exception e)
            {
                AppendTerm("ОШИБКА отправки: " + e.Message + "\n");
            }
        }

        void AppendTerm(string s)
        {
            if (InvokeRequired) { BeginInvoke(new Action<string>(AppendTerm), s); return; }
            if (txtTerm.TextLength > 200000) txtTerm.Text = txtTerm.Text.Substring(100000);
            txtTerm.AppendText(s.Replace("\r\n", "\n").Replace("\r", "\n").Replace("\n", Environment.NewLine));
        }

        // ==================== Общее ====================

        static Label Lbl(string t)
        {
            return new Label { Text = t, AutoSize = true, Padding = new Padding(0, 6, 0, 0) };
        }

        static Button Btn(string text, int width, EventHandler click)
        {
            Button b = new Button { Text = text, Width = width, Height = 25 };
            b.Click += click;
            return b;
        }

        static FlowLayoutPanel Row(params Control[] items)
        {
            FlowLayoutPanel p = new FlowLayoutPanel { AutoSize = true, WrapContents = false, Margin = new Padding(0, 0, 0, 2) };
            p.Controls.AddRange(items);
            return p;
        }

        static bool TryNum(string s, out double v)
        {
            return double.TryParse(s.Trim().Replace(',', '.'), NumberStyles.Float, CultureInfo.InvariantCulture, out v);
        }

        static string Num(double v)
        {
            return v.ToString("0.###", CultureInfo.InvariantCulture);
        }

        void Warn(string msg) { MessageBox.Show(this, msg, Text, MessageBoxButtons.OK, MessageBoxIcon.Warning); }

        bool Confirm(string msg)
        {
            return MessageBox.Show(this, msg, Text, MessageBoxButtons.YesNo, MessageBoxIcon.Question) == DialogResult.Yes;
        }

        void ApplySettings()
        {
            grid.EndEdit();
            settings.Interval = (int)numInterval.Value;
            settings.Timeout = (int)numTimeout.Value;
            settings.LogDir = txtDir.Text.Trim().Length > 0 ? txtDir.Text.Trim() : "logs";
            settings.AutoStart = chkAuto.Checked;
            List<Device> old = settings.Devices;
            settings.Devices = new List<Device>();
            foreach (DataGridViewRow r in grid.Rows)
            {
                if (r.IsNewRow) continue;
                string name = Convert.ToString(r.Cells[ColName].Value).Trim();
                string ip = Convert.ToString(r.Cells[ColIp].Value).Trim();
                if (name.Length == 0 || ip.Length == 0) continue;
                foreach (char c in Path.GetInvalidFileNameChars()) name = name.Replace(c, '_');
                r.Cells[ColName].Value = name;
                bool en = r.Cells[ColEnabled].Value is bool ? (bool)r.Cells[ColEnabled].Value : true;
                Device d = null;
                foreach (Device o in old) if (o.Name == name && o.Ip == ip) d = o;
                if (d == null) d = new Device { Name = name, Ip = ip };
                d.Enabled = en;
                d.Row = r.Index;
                settings.Devices.Add(d);
            }
            try { settings.Save(); }
            catch (Exception e) { AddLog("Не удалось сохранить настройки: " + e.Message); }
        }

        void StartCollect()
        {
            ApplySettings();
            if (settings.Devices.Count == 0)
            {
                Warn("Добавьте хотя бы одно устройство (имя и IP).");
                return;
            }
            try
            {
                collector = new Collector(settings, AddLog, SetStatus);
                collector.Start();
            }
            catch (Exception e)
            {
                Warn("Не удалось запустить: " + e.Message);
                return;
            }
            SetEditing(false);
        }

        void StopCollect()
        {
            if (collector != null) collector.Stop();
            collector = null;
            SetEditing(true);
        }

        void SetEditing(bool on)
        {
            btnStart.Enabled = on;
            btnStop.Enabled = !on;
            grid.Columns[ColEnabled].ReadOnly = !on;
            grid.Columns[ColName].ReadOnly = !on;
            grid.Columns[ColIp].ReadOnly = !on;
            grid.AllowUserToAddRows = on;
            grid.AllowUserToDeleteRows = on;
            numInterval.Enabled = numTimeout.Enabled = txtDir.Enabled = btnBrowse.Enabled = on;
        }

        void AddLog(string msg)
        {
            if (InvokeRequired) { BeginInvoke(new Action<string>(AddLog), msg); return; }
            DateTime now = DateTime.Now;
            if (txtLog.TextLength > 200000) txtLog.Text = txtLog.Text.Substring(100000);
            txtLog.AppendText(now.ToString("HH:mm:ss") + "  " + msg + Environment.NewLine);
            AppendDayFile("program_log", now, msg);
        }

        // Комментарий пользователя: в отдельный файл и в журнал программы
        void AddNote()
        {
            string text = txtNote.Text.Trim().Replace("\r", " ").Replace("\n", " ");
            if (text.Length == 0) return;
            AppendDayFile("comments", DateTime.Now, text);
            AddLog("КОММЕНТАРИЙ: " + text);
            txtNote.Clear();
        }

        // Дописывает строку «дата время  текст» в <папка логов>\<имя>_<ГГГГ-ММ-ДД>.txt
        void AppendDayFile(string prefix, DateTime now, string text)
        {
            try
            {
                string dir = settings.FullLogDir;
                Directory.CreateDirectory(dir);
                string file = Path.Combine(dir, prefix + "_" + now.ToString("yyyy-MM-dd", CultureInfo.InvariantCulture) + ".txt");
                bool isNew = !File.Exists(file);
                using (FileStream fs = new FileStream(file, FileMode.Append, FileAccess.Write, FileShare.ReadWrite))
                using (StreamWriter w = new StreamWriter(fs, new UTF8Encoding(isNew)))
                    w.Write(now.ToString("yyyy-MM-dd HH:mm:ss", CultureInfo.InvariantCulture) + "  " + text + "\r\n");
            }
            catch (Exception)
            {
                // файл занят — запись в файл пропускаем, в окне журнал всё равно виден
            }
        }

        void SetStatus(Device dev, string state, Dictionary<string, string> values)
        {
            if (InvokeRequired) { BeginInvoke(new Action<Device, string, Dictionary<string, string>>(SetStatus), dev, state, values); return; }
            if (dev.Row < 0 || dev.Row >= grid.Rows.Count) return;
            DataGridViewRow r = grid.Rows[dev.Row];
            r.Cells[ColState].Value = state;
            r.Cells[ColState].Style.ForeColor = state.StartsWith("OK") ? Color.DarkGreen : Color.Firebrick;
            if (values == null) return;
            for (int i = 0; i < ValueColumns.GetLength(0); i++)
            {
                string key = ValueColumns[i, 0];
                string v;
                if (!values.TryGetValue(key, out v)) v = "—";
                else if (key == "on") v = v == "1" ? "ВКЛ" : "ВЫКЛ";
                else if (key == "up")
                {
                    long sec;
                    if (long.TryParse(v, out sec))
                        v = (sec / 86400 > 0 ? (sec / 86400) + " д " : "") + (sec % 86400 / 3600).ToString("00") + ":" + (sec % 3600 / 60).ToString("00");
                }
                r.Cells[key].Value = v;
            }
            if (grid.CurrentRow != null && grid.CurrentRow.Index == dev.Row && txtSet.Text.Length == 0)
                OnSelectDevice();
            if (values.ContainsKey("on"))
                r.Cells["on"].Style.ForeColor = values["on"] == "1" ? Color.DarkGreen : Color.Firebrick;
        }

        void OnClosing(object sender, FormClosingEventArgs e)
        {
            if (collector != null && collector.Running &&
                MessageBox.Show(this, "Идёт сбор логов. Остановить и выйти?", Text,
                    MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes)
            {
                e.Cancel = true;
                return;
            }
            if (collector != null) collector.Stop();
            ApplySettings();
            if (port != null) CloseSerial();
            tray.Visible = false;
        }
    }

    static class Program
    {
        [STAThread]
        static void Main()
        {
            bool created;
            using (Mutex m = new Mutex(true, "ESP32LogCollector_" + Application.StartupPath.GetHashCode(), out created))
            {
                if (!created)
                {
                    MessageBox.Show("Программа уже запущена из этой папки.", "Сборщик логов ESP32");
                    return;
                }
                Application.EnableVisualStyles();
                Application.SetCompatibleTextRenderingDefault(false);
                Application.Run(new MainForm());
            }
        }
    }
}
