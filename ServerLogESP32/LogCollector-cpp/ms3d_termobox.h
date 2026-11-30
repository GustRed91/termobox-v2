#ifndef MS3D_TERMOBOX_H
#define MS3D_TERMOBOX_H

#include <QWidget>
#include <QString>
#include <QStringDecoder>
#include <QVector>

#include <functional>
#include <memory>
#include <string>

#include "termobox.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTimer;
class QToolButton;

/**
 * @brief Окно настройки термобоксов ESP32 (перенос программы ESP32_LogCollector).
 *
 * Вкладка «Сбор и управление по сети» — таблица боксов, периодический опрос
 * с записью CSV (log_<имя>_<дата>.csv), журнал программы, комментарии,
 * управление выбранным боксом (уставка, ПИД, регулирование, часы, IP, перезапуски).
 * Вкладка «USB (COM-порт)» — терминал бокса, запись IP, часы, быстрые команды.
 *
 * Логика опроса, CSV и команд — библиотека 3rdparty/termobox (termobox::Logger,
 * termobox::Device, termobox::SerialPort). Настройки — Termobox.ini в корне
 * приложения (Config.ini целиком перезаписывается окном стереопар).
 *
 * Закрытие окна только скрывает его: сбор продолжается, пока работает программа.
 */
class MS3D_Termobox : public QWidget
{
    Q_OBJECT

public:
    explicit MS3D_Termobox(QWidget* parent = nullptr);
    ~MS3D_Termobox() override;

    /// Запуск сбора при старте программы, если включено «Начинать сбор при запуске».
    void autoStartIfEnabled();
    bool isCollecting() const;
    /// Остановить сбор, закрыть COM-порт и сохранить настройки (выход из программы).
    void shutdown();

    static QString settingsPath();

    // ---- Камеры в термобоксах ----

    /// Камера для выпадающего списка столбца «IP-адрес камеры».
    struct CameraChoice {
        QString ip;            ///< хранится в таблице
        QString description;   ///< «Stereo_1, левая (верхняя)»
    };
    /// Источник списка камер (окно стереопар): вызывается при каждом открытии списка.
    void setCameraProvider(std::function<QVector<CameraChoice>()> provider);

    /// Показания термобокса для проверки температуры перед снимком мониторинга.
    struct TempReading {
        QString boxName;
        QString boxIp;
        QString cameraIp;
        bool ok = false;          ///< есть связь и в ответе есть уставка и T камеры
        double setpoint = 0.0;    ///< «Уставка», °C
        double temperature = 0.0; ///< «T камеры», °C
        QString error;            ///< причина, если !ok
        double deviation() const { return temperature - setpoint; }
    };
    /// Есть ли боксы для проверки: с галочкой «Вкл» и выбранной камерой.
    bool hasBoxesWithCamera() const;
    /**
     * @brief Опросить боксы с галочкой «Вкл» и выбранной камерой (параллельно, в фоне).
     * done вызывается в потоке окна; если окно удалено раньше — не вызывается.
     * Показания пишутся в журнал термобоксов (program_log_*.txt).
     */
    void checkTemperatures(std::function<void(const QVector<TempReading>&)> done);
    /// Окно предупреждения со звуком (не модальное: мониторинг продолжается).
    static void alarm(QWidget* parent, const QString& title, const QString& text);

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    struct DeviceRow {
        QString name;
        QString ip;
        bool enabled = true;
        QString cameraIp;   ///< камера в этом термобоксе
    };

    /// Передача сообщений из рабочих потоков в окно; после удаления окна — в никуда.
    struct Sink;

    void buildUi();
    QWidget* buildMainTab();
    QWidget* buildControlPanel();
    QWidget* buildUsbTab();

    void loadSettings();
    void saveSettings();
    void applySettings();               ///< окно -> m_logger (+ сохранение)
    QString fullLogDir() const;
    QVector<DeviceRow> tableDevices(bool onlyEnabled) const;
    void addDeviceRow(const DeviceRow& d);

    void startCollect();
    void stopCollect();
    void setEditing(bool on);

    // Управление по сети
    termobox::DevicePtr selectedDevice() const;
    void onSelectDevice();
    /// Команда выбранному боксу в фоновом потоке, ответ — в журнал.
    void runCommand(const QString& what, bool needV2,
        std::function<std::string(termobox::Device&)> cmd);
    void syncAllClocks();
    void changeIpOverNetwork();

    // Статус опроса (поток окна)
    void setStatus(const termobox::DevicePtr& dev, bool ok, const termobox::Values& values);

    // USB
    void refreshPorts();
    void toggleSerial();
    void closeSerial();
    void sendSerial(const QString& cmd);
    void pollSerial();
    void appendTerm(const QString& s);

    // Журнал
    void addLog(const QString& msg);            ///< в окно и в program_log_*.txt
    void appendLogLine(const QString& line);    ///< уже с временем, только окно
    void addNote();

    void warn(const QString& msg);
    bool confirm(const QString& msg);

    // ---- данные ----
    std::unique_ptr<termobox::Logger> m_logger;
    std::shared_ptr<Sink> m_sink;
    QVector<termobox::DevicePtr> m_rowDevices;   ///< строки таблицы во время сбора
    std::function<QVector<CameraChoice>()> m_cameraProvider;

    int m_interval = 10;
    int m_timeout = 5;
    QString m_logDir = QStringLiteral("data/termobox");
    bool m_autoStart = false;
    QString m_comPort;

    // ---- сеть ----
    QTableWidget* m_grid = nullptr;
    QSpinBox* m_intervalSpin = nullptr;
    QSpinBox* m_timeoutSpin = nullptr;
    QLineEdit* m_dirEdit = nullptr;
    QToolButton* m_browseButton = nullptr;
    QCheckBox* m_autoCheck = nullptr;
    QPushButton* m_startButton = nullptr;
    QPushButton* m_stopButton = nullptr;
    QPushButton* m_addRowButton = nullptr;
    QPushButton* m_removeRowButton = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QLineEdit* m_noteEdit = nullptr;

    QLabel* m_selectedLabel = nullptr;
    QLineEdit* m_setEdit = nullptr;
    QLineEdit* m_kpEdit = nullptr;
    QLineEdit* m_kiEdit = nullptr;
    QLineEdit* m_kdEdit = nullptr;
    QPushButton* m_heaterButton = nullptr;
    QPushButton* m_cameraButton = nullptr;
    QPushButton* m_camRebootButton = nullptr;
    QLineEdit* m_netIpEdit = nullptr;
    QLineEdit* m_netGwEdit = nullptr;
    QLineEdit* m_netMaskEdit = nullptr;

    void openSensorsDialog();
    void refreshCameraButtons();

    // ---- USB ----
    termobox::SerialPort m_serial;
    QTimer* m_serialTimer = nullptr;
    QStringDecoder m_serialDecoder{ QStringDecoder::Utf8 };
    QComboBox* m_portCombo = nullptr;
    QPushButton* m_connectButton = nullptr;
    QPlainTextEdit* m_term = nullptr;
    QLineEdit* m_cmdEdit = nullptr;
    QLineEdit* m_usbIpEdit = nullptr;
    QLineEdit* m_usbGwEdit = nullptr;
    QLineEdit* m_usbMaskEdit = nullptr;
};

#endif // MS3D_TERMOBOX_H
