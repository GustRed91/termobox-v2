#include "ms3d_termobox.h"

#include "ms3d_camera.h"   // MSCamera::appRootDir

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QStyledItemDelegate>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <mutex>
#include <thread>
#include <vector>

#ifdef _WIN32
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>   // MessageBeep
#endif

// ---------------------------------------------------------------------------
// Передача из рабочих потоков в окно
// ---------------------------------------------------------------------------

struct MS3D_Termobox::Sink
{
    std::mutex mu;
    MS3D_Termobox* target = nullptr;

    /// f(окно) выполнится в потоке окна; если окно уже удалено — ничего.
    void post(std::function<void(MS3D_Termobox*)> f)
    {
        std::lock_guard<std::mutex> lock(mu);
        if (!target) return;
        MS3D_Termobox* w = target;
        // Событие, поставленное до удаления окна, удалит ~QObject
        QMetaObject::invokeMethod(w, [w, f]() { f(w); }, Qt::QueuedConnection);
    }

    void detach()
    {
        std::lock_guard<std::mutex> lock(mu);
        target = nullptr;
    }
};

namespace {

// Столбцы с параметрами прибора: ключ JSON, заголовок
struct ValueColumn { const char* key; const char* title; };
const ValueColumn kValueColumns[] = {
    { "date", "Дата прибора" }, { "time", "Время прибора" },
    { "c", "Уставка, °C" }, { "t", "T камеры, °C" }, { "h", "T ТЭНа, °C" }, { "a", "Ошибка, °C" },
    { "tb", "T корпуса, °C" }, { "ta", "T окруж., °C" }, { "pid", "Выход ПИД (0-255)" },
    { "pwm", "ШИМ ТЭНа (0-255)" }, { "ten_state", "Защита ТЭНа" }, { "ten_avg", "T ТЭНа средняя, °C" },
    { "relay", "Реле камеры" }, { "cam_state", "Камера" }, { "cam_latched", "Камера включена (флаг)" },
    { "cam_reboots", "Перезагрузок камеры" },
    { "kp", "KP" }, { "ki", "KI" }, { "kd", "KD" }, { "on", "Регулирование" },
    { "fault", "Отказов датчика камеры" }, { "up", "Работает" }, { "ip", "IP прибора" },
    { "mac", "MAC" }, { "fw", "Прошивка" },
};
constexpr int kValueCount = int(sizeof(kValueColumns) / sizeof(kValueColumns[0]));
enum { ColEnabled = 0, ColName, ColIp, ColCamIp, ColState, ColFirstValue };
// Цвета «есть связь / нет связи» — читаются и в светлой, и в тёмной теме
const QColor kOkColor(40, 170, 40);
const QColor kErrColor(220, 60, 60);

int valueColumn(const char* key)
{
    for (int i = 0; i < kValueCount; ++i)
        if (qstrcmp(kValueColumns[i].key, key) == 0)
            return ColFirstValue + i;
    return -1;
}

/// Заголовки столбцов снизу вверх, чтобы узкие столбцы помещались в окно.
class VerticalTextHeader : public QHeaderView
{
public:
    explicit VerticalTextHeader(QWidget* parent) : QHeaderView(Qt::Horizontal, parent) {}

    QSize sizeHint() const override
    {
        QSize s = QHeaderView::sizeHint();
        int h = 40;
        if (model())
            for (int i = 0; i < count(); ++i)
                h = std::max(h, fontMetrics().horizontalAdvance(headerText(i)) + 14);
        s.setHeight(std::min(h, 160));
        return s;
    }

protected:
    QSize sectionSizeFromContents(int) const override
    {
        return QSize(fontMetrics().height() + 10, sizeHint().height());
    }

    void paintSection(QPainter* p, const QRect& rect, int logicalIndex) const override
    {
        if (!rect.isValid()) return;
        QStyleOptionHeader opt;
        initStyleOption(&opt);
        opt.rect = rect;
        opt.section = logicalIndex;
        opt.text.clear();
        style()->drawControl(QStyle::CE_Header, &opt, p, this);

        p->save();
        p->setClipRect(rect);
        p->translate(rect.left(), rect.bottom());
        p->rotate(-90);
        const QRect r(6, 0, rect.height() - 10, rect.width());
        p->setPen(palette().color(QPalette::ButtonText));
        p->drawText(r, Qt::AlignLeft | Qt::AlignVCenter,
            fontMetrics().elidedText(headerText(logicalIndex), Qt::ElideRight, r.width()));
        p->restore();
    }

private:
    QString headerText(int i) const
    {
        return model()->headerData(i, orientation(), Qt::DisplayRole).toString();
    }
};

QLabel* lbl(const QString& t, QWidget* parent)
{
    return new QLabel(t, parent);
}

QPushButton* btn(const QString& t, QWidget* parent)
{
    return new QPushButton(t, parent);
}

QHBoxLayout* row(std::initializer_list<QWidget*> items, bool stretch = true)
{
    auto* l = new QHBoxLayout();
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(6);
    for (QWidget* w : items)
        l->addWidget(w);
    if (stretch) l->addStretch(1);
    return l;
}

bool tryNum(const QString& s, double& v)
{
    bool ok = false;
    v = s.trimmed().replace(',', '.').toDouble(&ok);   // toDouble — всегда с точкой
    return ok;
}

QString num(double v)
{
    return QString::fromStdString(termobox::formatNumber(v, 3));
}

bool isIpv4(const QString& s, QString& normalized)
{
    QHostAddress a;
    if (!a.setAddress(s.trimmed()) || a.protocol() != QAbstractSocket::IPv4Protocol)
        return false;
    normalized = a.toString();
    return true;
}

QString trimmed(const std::string& s)
{
    return QString::fromStdString(s).trimmed();
}

QString cellText(const QTableWidget* t, int r, int c)
{
    const QTableWidgetItem* it = t->item(r, c);
    return it ? it->text().trimmed() : QString();
}

/// Столбец «IP-адрес камеры»: выпадающий список камер стереопар.
/// В ячейке хранится только IP; пустая строка — камера не указана.
class CameraDelegate : public QStyledItemDelegate
{
public:
    using Provider = std::function<QVector<MS3D_Termobox::CameraChoice>()>;
    CameraDelegate(const Provider* provider, QObject* parent)
        : QStyledItemDelegate(parent), m_provider(provider) {}

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex& index) const override
    {
        auto* combo = new QComboBox(parent);
        combo->addItem(QObject::tr("(не указана)"), QString());
        const QString current = index.data(Qt::EditRole).toString().trimmed();
        bool found = current.isEmpty();
        const QVector<MS3D_Termobox::CameraChoice> list =
            (m_provider && *m_provider) ? (*m_provider)() : QVector<MS3D_Termobox::CameraChoice>();
        for (const MS3D_Termobox::CameraChoice& c : list) {
            combo->addItem(c.description.isEmpty() ? c.ip : c.ip + QStringLiteral("  —  ") + c.description, c.ip);
            if (c.ip == current) found = true;
        }
        if (!found)   // камера убрана из стереопар — значение не теряем
            combo->addItem(current + QObject::tr("  —  нет в стереопарах"), current);
        // Выбор в списке сразу записывается в таблицу
        auto* self = const_cast<CameraDelegate*>(this);
        QObject::connect(combo, &QComboBox::activated, self, [self, combo]() {
            emit self->commitData(combo);
            emit self->closeEditor(combo);
        });
        return combo;
    }

    void setEditorData(QWidget* editor, const QModelIndex& index) const override
    {
        auto* combo = static_cast<QComboBox*>(editor);
        const int i = combo->findData(index.data(Qt::EditRole).toString().trimmed());
        combo->setCurrentIndex(std::max(0, i));
        // Список шире узкой ячейки — подписи камер видны целиком
        combo->view()->setMinimumWidth(combo->view()->sizeHintForColumn(0) + 24);
        QTimer::singleShot(0, combo, [combo]() { combo->showPopup(); });   // список выпадает сразу
    }

    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override
    {
        model->setData(index, static_cast<QComboBox*>(editor)->currentData().toString(), Qt::EditRole);
    }

private:
    const Provider* m_provider;
};

/// Имя бокса идёт в имя файла — без запрещённых символов
QString safeFileName(QString name)
{
    for (QChar c : QStringLiteral("<>:\"/\\|?*"))
        name.replace(c, '_');
    return name;
}

} // namespace

// ---------------------------------------------------------------------------
// Создание
// ---------------------------------------------------------------------------

MS3D_Termobox::MS3D_Termobox(QWidget* parent)
    : QWidget(parent, Qt::Window)
    , m_logger(std::make_unique<termobox::Logger>())
    , m_sink(std::make_shared<Sink>())
{
    m_sink->target = this;
    loadSettings();
    buildUi();
    setWindowTitle(tr("Термобоксы ESP32: сбор логов и управление"));
    resize(1150, 740);

    std::shared_ptr<Sink> sink = m_sink;
    m_logger->onLog([sink](const std::string& line) {
        const QString text = QString::fromStdString(line);
        sink->post([text](MS3D_Termobox* w) { w->appendLogLine(text); });
    });
    m_logger->onStatus([sink](const termobox::DevicePtr& dev, bool ok,
                           const termobox::Values& values, const std::string&) {
        sink->post([dev, ok, values](MS3D_Termobox* w) { w->setStatus(dev, ok, values); });
    });

    applySettings();
    addLog(tr("Настройки термобоксов: %1").arg(QDir::toNativeSeparators(settingsPath())));
}

MS3D_Termobox::~MS3D_Termobox()
{
    shutdown();
    m_sink->detach();
}

void MS3D_Termobox::shutdown()
{
    if (m_logger && m_logger->running()) {
        m_logger->stop();          // ждёт текущий опрос, дописывает CSV
        setEditing(true);
    }
    if (m_serial.isOpen())
        closeSerial();
    if (m_grid)
        applySettings();   // и сохранение
}

void MS3D_Termobox::autoStartIfEnabled()
{
    if (m_autoStart && !isCollecting())
        startCollect();
}

bool MS3D_Termobox::isCollecting() const
{
    return m_logger && m_logger->running();
}

void MS3D_Termobox::closeEvent(QCloseEvent* event)
{
    // Окно только скрывается, сбор продолжается
    applySettings();
    if (isCollecting())
        addLog(tr("Окно закрыто, сбор логов продолжается"));
    QWidget::closeEvent(event);
}

QString MS3D_Termobox::settingsPath()
{
    return QDir(MSCamera::appRootDir()).absoluteFilePath("Termobox.ini");
}

void MS3D_Termobox::buildUi()
{
    auto* tabs = new QTabWidget(this);
    tabs->addTab(buildMainTab(), tr("Сбор и управление по сети"));
    tabs->addTab(buildUsbTab(), tr("USB (COM-порт): IP, время, команды"));
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(4, 4, 4, 4);
    l->addWidget(tabs);
}

// ---------------------------------------------------------------------------
// Вкладка «Сбор и управление»
// ---------------------------------------------------------------------------

QWidget* MS3D_Termobox::buildMainTab()
{
    auto* page = new QWidget(this);

    // --- таблица устройств ---
    m_grid = new QTableWidget(0, ColFirstValue + kValueCount, page);
    m_grid->setHorizontalHeader(new VerticalTextHeader(m_grid));
    QStringList headers{ tr("Вкл"), tr("Имя (в имени файла)"), tr("IP-адрес"), tr("IP-адрес камеры"), tr("Связь") };
    for (const ValueColumn& c : kValueColumns)
        headers << QString::fromUtf8(c.title);
    m_grid->setHorizontalHeaderLabels(headers);
    for (int c = 0; c < m_grid->columnCount(); ++c)
        m_grid->horizontalHeaderItem(c)->setToolTip(headers[c]);
    m_grid->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_grid->horizontalHeader()->setMinimumSectionSize(24);
    m_grid->horizontalHeader()->setStretchLastSection(true);
    m_grid->verticalHeader()->setDefaultSectionSize(m_grid->fontMetrics().height() + 8);
    m_grid->verticalHeader()->setFixedWidth(24);
    m_grid->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_grid->setSelectionMode(QAbstractItemView::SingleSelection);
    m_grid->setWordWrap(false);
    m_grid->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::SelectedClicked
        | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed);
    connect(m_grid->selectionModel(), &QItemSelectionModel::currentRowChanged,
        this, [this]() { onSelectDevice(); });
    m_grid->horizontalHeaderItem(ColCamIp)->setToolTip(
        tr("Камера, установленная в этом термобоксе (щелчок — список камер стереопар).\n"
           "Перед снимками мониторинга проверяются боксы с галочкой «Вкл» и выбранной камерой"));
    m_grid->setItemDelegateForColumn(ColCamIp, new CameraDelegate(&m_cameraProvider, m_grid));
    // Щелчок по ячейке камеры — сразу список (и во время сбора)
    connect(m_grid, &QTableWidget::cellClicked, this, [this](int r, int c) {
        if (c == ColCamIp)
            if (QTableWidgetItem* it = m_grid->item(r, c)) m_grid->editItem(it);
    });

    auto* del = new QShortcut(QKeySequence::Delete, m_grid);
    del->setContext(Qt::WidgetShortcut);   // в редакторе ячейки Del стирает текст
    connect(del, &QShortcut::activated, this, [this]() {
        if (m_removeRowButton->isEnabled()) m_removeRowButton->click();
    });

    m_addRowButton = btn(tr("Добавить бокс"), page);
    m_removeRowButton = btn(tr("Удалить бокс"), page);
    connect(m_addRowButton, &QPushButton::clicked, this, [this]() {
        addDeviceRow(DeviceRow{});
        const int r = m_grid->rowCount() - 1;
        m_grid->setCurrentCell(r, ColName);
        m_grid->editItem(m_grid->item(r, ColName));
    });
    connect(m_removeRowButton, &QPushButton::clicked, this, [this]() {
        const int r = m_grid->currentRow();
        if (r < 0) return;
        const QString name = cellText(m_grid, r, ColName);
        if (!name.isEmpty() && !confirm(tr("Удалить бокс «%1» из таблицы?").arg(name)))
            return;
        m_grid->removeRow(r);
        applySettings();
    });

    auto* gbDev = new QGroupBox(tr("Устройства (Del — удалить выделенный бокс)"), page);
    auto* devLayout = new QVBoxLayout(gbDev);
    devLayout->addLayout(row({ m_addRowButton, m_removeRowButton }));
    devLayout->addWidget(m_grid, 1);

    // --- параметры сбора ---
    m_startButton = btn(tr("▶ Старт"), page);
    m_stopButton = btn(tr("■ Стоп"), page);
    m_stopButton->setEnabled(false);
    auto* openButton = btn(tr("Папка логов"), page);
    m_intervalSpin = new QSpinBox(page);
    m_intervalSpin->setRange(1, 86400);
    m_intervalSpin->setValue(std::clamp(m_interval, 1, 86400));
    m_timeoutSpin = new QSpinBox(page);
    m_timeoutSpin->setRange(1, 60);
    m_timeoutSpin->setValue(std::clamp(m_timeout, 1, 60));
    m_dirEdit = new QLineEdit(m_logDir, page);
    m_dirEdit->setMinimumWidth(220);
    m_dirEdit->setToolTip(tr("Относительный путь — от папки программы"));
    m_browseButton = new QToolButton(page);
    m_browseButton->setText("...");
    m_autoCheck = new QCheckBox(tr("Начинать сбор при запуске программы"), page);
    m_autoCheck->setChecked(m_autoStart);

    connect(m_startButton, &QPushButton::clicked, this, [this]() { startCollect(); });
    connect(m_stopButton, &QPushButton::clicked, this, [this]() { stopCollect(); });
    connect(openButton, &QPushButton::clicked, this, [this]() {
        applySettings();
        QDir().mkpath(fullLogDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(fullLogDir()));
    });
    connect(m_browseButton, &QToolButton::clicked, this, [this]() {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Папка логов"), fullLogDir());
        if (!dir.isEmpty()) m_dirEdit->setText(QDir::toNativeSeparators(dir));
    });
    connect(m_autoCheck, &QCheckBox::toggled, this, [this]() { applySettings(); });

    auto* opts = row({ m_startButton, m_stopButton, openButton,
        lbl(tr("Интервал, с:"), page), m_intervalSpin, lbl(tr("Таймаут, с:"), page), m_timeoutSpin,
        lbl(tr("Папка логов:"), page), m_dirEdit, m_browseButton, m_autoCheck });

    // --- комментарии по ходу эксперимента ---
    m_noteEdit = new QLineEdit(page);
    m_noteEdit->setMinimumWidth(400);
    auto* noteButton = btn(tr("Записать"), page);
    connect(m_noteEdit, &QLineEdit::returnPressed, this, [this]() { addNote(); });
    connect(noteButton, &QPushButton::clicked, this, [this]() { addNote(); });
    auto* noteRow = new QHBoxLayout();
    noteRow->setContentsMargins(0, 0, 0, 0);
    noteRow->addWidget(lbl(tr("Комментарий:"), page));
    noteRow->addWidget(m_noteEdit, 1);
    noteRow->addWidget(noteButton);
    noteRow->addWidget(lbl(tr("(Enter — записать)"), page));

    // --- журнал ---
    m_log = new QPlainTextEdit(page);
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(5000);
    m_log->setFont(QFont("Consolas", 9));
    auto* gbLog = new QGroupBox(tr("Журнал"), page);
    auto* logLayout = new QVBoxLayout(gbLog);
    logLayout->addWidget(m_log);

    // --- управление ---
    auto* gbCtl = new QGroupBox(tr("Управление выбранным боксом по сети"), page);
    auto* ctlLayout = new QVBoxLayout(gbCtl);
    auto* scroll = new QScrollArea(gbCtl);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(buildControlPanel());
    ctlLayout->addWidget(scroll);

    auto* bottom = new QSplitter(Qt::Horizontal, page);
    bottom->addWidget(gbCtl);
    bottom->addWidget(gbLog);
    bottom->setStretchFactor(0, 1);
    bottom->setStretchFactor(1, 1);
    bottom->setSizes({ 600, 550 });

    auto* split = new QSplitter(Qt::Vertical, page);
    split->addWidget(gbDev);
    split->addWidget(bottom);
    split->setStretchFactor(0, 45);
    split->setStretchFactor(1, 55);

    auto* l = new QVBoxLayout(page);
    l->setContentsMargins(4, 4, 4, 4);
    l->addLayout(opts);
    l->addLayout(noteRow);
    l->addWidget(split, 1);

    // Таблица — после создания всех полей (выбор строки заполняет управление)
    QSettings s(settingsPath(), QSettings::IniFormat);
    const int n = s.beginReadArray("Devices");
    QVector<DeviceRow> rows;
    for (int i = 0; i < n; ++i) {
        s.setArrayIndex(i);
        DeviceRow d;
        d.name = s.value("name").toString();
        d.ip = s.value("ip").toString();
        d.enabled = s.value("enabled", true).toBool();
        d.cameraIp = s.value("cameraIp").toString().trimmed();
        if (!d.ip.isEmpty()) rows << d;
    }
    s.endArray();
    if (!QFile::exists(settingsPath())) {
        rows << DeviceRow{ "device1", "192.168.121.101", true }
             << DeviceRow{ "device2", "192.168.121.112", true };
    }
    for (const DeviceRow& d : rows)
        addDeviceRow(d);
    // Камера выбирается и во время сбора — сохраняем сразу
    connect(m_grid, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* it) {
        if (it->column() != ColCamIp) return;
        it->setToolTip(it->text().isEmpty() ? tr("Камера не указана — бокс не проверяется перед снимками")
                                            : tr("Камера %1").arg(it->text()));
        saveSettings();
    });
    return page;
}

QWidget* MS3D_Termobox::buildControlPanel()
{
    auto* panel = new QWidget(this);
    auto* t = new QVBoxLayout(panel);
    t->setContentsMargins(0, 0, 0, 0);
    t->setSpacing(4);

    m_selectedLabel = new QLabel(tr("Выберите бокс в таблице"), panel);
    QFont bold = m_selectedLabel->font();
    bold.setBold(true);
    m_selectedLabel->setFont(bold);
    t->addWidget(m_selectedLabel);

    // Уставка
    m_setEdit = new QLineEdit(panel);
    m_setEdit->setFixedWidth(60);
    auto* bSet = btn(tr("Установить уставку"), panel);
    connect(bSet, &QPushButton::clicked, this, [this]() {
        double v;
        if (!tryNum(m_setEdit->text(), v) || v < -20 || v > 50) {
            warn(tr("Уставка должна быть числом от -20 до 50 °C."));
            return;
        }
        runCommand(tr("Уставка %1 °C").arg(num(v)), false,
            [v](termobox::Device& d) { return d.setSetpoint(v); });
    });
    t->addLayout(row({ lbl(tr("Уставка, °C:"), panel), m_setEdit, bSet, lbl(tr("(от -20 до 50)"), panel) }));

    // ПИД
    m_kpEdit = new QLineEdit(panel);
    m_kiEdit = new QLineEdit(panel);
    m_kdEdit = new QLineEdit(panel);
    for (QLineEdit* e : { m_kpEdit, m_kiEdit, m_kdEdit })
        e->setFixedWidth(55);
    auto* bPid = btn(tr("Установить ПИД"), panel);
    connect(bPid, &QPushButton::clicked, this, [this]() {
        double kp, ki, kd;
        if (!tryNum(m_kpEdit->text(), kp) || !tryNum(m_kiEdit->text(), ki) || !tryNum(m_kdEdit->text(), kd)) {
            warn(tr("Введите все три коэффициента KP, KI, KD числами (например 100, 0.4, 0)."));
            return;
        }
        runCommand(tr("ПИД KP=%1 KI=%2 KD=%3").arg(num(kp), num(ki), num(kd)), false,
            [kp, ki, kd](termobox::Device& d) { return d.setPid(kp, ki, kd); });
    });
    t->addLayout(row({ lbl("KP:", panel), m_kpEdit, lbl("KI:", panel), m_kiEdit,
        lbl("KD:", panel), m_kdEdit, bPid }));

    // Регулирование, камера, датчики и часы
    m_heaterButton = btn(tr("ТЭН ВКЛ"), panel);
    m_cameraButton = btn(tr("Камера ВКЛ"), panel);
    m_camRebootButton = btn(tr("Перезагрузить камеру"), panel);
    auto* bSensors = btn(tr("Датчики..."), panel);
    auto* bTime = btn(tr("Время = ПК (этот бокс)"), panel);
    auto* bTimeAll = btn(tr("Время = ПК (все боксы)"), panel);
    connect(m_heaterButton, &QPushButton::clicked, this, [this]() {
        const int r = m_grid->currentRow();
        if (r < 0) { warn(tr("Выберите бокс в таблице.")); return; }
        QTableWidgetItem* it = m_grid->item(r, valueColumn("on"));
        const QString raw = it ? it->data(Qt::UserRole).toString() : QString();
        const bool on = raw == QStringLiteral("1") || raw == QStringLiteral("true");
        runCommand(on ? tr("ТЭН ВЫКЛ") : tr("ТЭН ВКЛ"), true,
            [on](termobox::Device& d) { return d.setRegulation(!on); });
    });
    connect(m_cameraButton, &QPushButton::clicked, this, [this]() {
        const int r = m_grid->currentRow();
        if (r < 0) { warn(tr("Выберите бокс в таблице.")); return; }
        QTableWidgetItem* cit = m_grid->item(r, valueColumn("relay"));
        const QString craw = cit ? cit->data(Qt::UserRole).toString() : QString();
        const bool on = craw == QStringLiteral("1") || craw == QStringLiteral("true");
        if (!on) {
            double t = 0;
            if (tryNum(cellText(m_grid, r, valueColumn("t")), t) && (t < -5.0 || t > 45.0)) {
                if (!confirm(tr("Температура объектива %1 °C вне рабочего диапазона -5…+45 °C.\n"
                                "Включить камеру принудительно?").arg(num(t))))
                    return;
            }
        }
        runCommand(on ? tr("Камера ВЫКЛ") : tr("Камера ВКЛ"), true,
            [on](termobox::Device& d) { return d.setCameraPower(!on); });
    });
    connect(m_camRebootButton, &QPushButton::clicked, this, [this]() {
        if (selectedDevice() && confirm(tr("Перезагрузить камеру импульсом 10 с?")))
            runCommand(tr("Перезагрузка камеры"), true,
                [](termobox::Device& d) { return d.rebootCamera(); });
    });
    connect(bSensors, &QPushButton::clicked, this, [this]() { openSensorsDialog(); });
    connect(bTime, &QPushButton::clicked, this, [this]() {
        runCommand(tr("Синхронизация часов"), true, [](termobox::Device& d) { return d.syncTime(); });
    });
    connect(bTimeAll, &QPushButton::clicked, this, [this]() { syncAllClocks(); });
    t->addLayout(row({ m_heaterButton, m_cameraButton, m_camRebootButton, bSensors, bTime, bTimeAll }));

    // Смена IP
    m_netIpEdit = new QLineEdit(panel);
    m_netGwEdit = new QLineEdit(panel);
    m_netMaskEdit = new QLineEdit("255.255.255.0", panel);
    for (QLineEdit* e : { m_netIpEdit, m_netGwEdit, m_netMaskEdit })
        e->setFixedWidth(105);
    auto* bNet = btn(tr("Сменить IP"), panel);
    connect(bNet, &QPushButton::clicked, this, [this]() { changeIpOverNetwork(); });
    t->addLayout(row({ lbl(tr("Новый IP:"), panel), m_netIpEdit, lbl(tr("шлюз:"), panel), m_netGwEdit,
        lbl(tr("маска:"), panel), m_netMaskEdit, bNet }));

    // Перезапуски и SD
    auto* bEth = btn(tr("Перезапуск Ethernet"), panel);
    auto* bReboot = btn(tr("Перезагрузка платы"), panel);
    auto* bSd = btn(tr("Файлы на SD-карте"), panel);
    connect(bEth, &QPushButton::clicked, this, [this]() {
        if (selectedDevice() && confirm(tr("Перезапустить сетевой модуль W5500 на выбранном боксе?")))
            runCommand(tr("Перезапуск W5500"), false, [](termobox::Device& d) { return d.resetW5500(); });
    });
    connect(bReboot, &QPushButton::clicked, this, [this]() {
        if (selectedDevice() && confirm(tr("Перезагрузить ESP32 на выбранном боксе?")))
            runCommand(tr("Перезагрузка ESP32"), false, [](termobox::Device& d) { return d.resetEsp32(); });
    });
    connect(bSd, &QPushButton::clicked, this, [this]() {
        runCommand(tr("Список файлов на SD"), false, [](termobox::Device& d) { return d.listSdFiles(); });
    });
    t->addLayout(row({ bEth, bReboot, bSd }));

    auto* note = new QLabel(tr("Регулирование ВКЛ/ВЫКЛ, время и смена IP по сети работают только с прошивкой v2 "
        "(столбец «Прошивка»). Со старой прошивкой работают уставка, ПИД, перезапуски и список файлов."), panel);
    note->setWordWrap(true);
    note->setStyleSheet("color: dimgray;");
    t->addWidget(note);
    t->addStretch(1);
    return panel;
}

void MS3D_Termobox::addDeviceRow(const DeviceRow& d)
{
    const int r = m_grid->rowCount();
    m_grid->insertRow(r);
    auto* en = new QTableWidgetItem();
    en->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
    en->setCheckState(d.enabled ? Qt::Checked : Qt::Unchecked);
    m_grid->setItem(r, ColEnabled, en);
    m_grid->setItem(r, ColName, new QTableWidgetItem(d.name));
    m_grid->setItem(r, ColIp, new QTableWidgetItem(d.ip));
    if (!m_rowDevices.isEmpty())   // во время сбора имя и IP не редактируются
        for (int c : { int(ColName), int(ColIp) })
            m_grid->item(r, c)->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    auto* cam = new QTableWidgetItem(d.cameraIp);
    cam->setToolTip(d.cameraIp.isEmpty() ? tr("Камера не указана — бокс не проверяется перед снимками")
                                         : tr("Камера %1").arg(d.cameraIp));
    m_grid->setItem(r, ColCamIp, cam);
    // Значения прибора только для чтения (фон по палитре — светлая и тёмная темы)
    for (int c = ColState; c < m_grid->columnCount(); ++c) {
        auto* it = new QTableWidgetItem();
        it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        m_grid->setItem(r, c, it);
    }
}

QVector<MS3D_Termobox::DeviceRow> MS3D_Termobox::tableDevices(bool onlyEnabled) const
{
    QVector<DeviceRow> out;
    for (int r = 0; r < m_grid->rowCount(); ++r) {
        DeviceRow d;
        d.name = cellText(m_grid, r, ColName);
        d.ip = cellText(m_grid, r, ColIp);
        const QTableWidgetItem* en = m_grid->item(r, ColEnabled);
        d.enabled = !en || en->checkState() == Qt::Checked;
        d.cameraIp = cellText(m_grid, r, ColCamIp);
        if (d.ip.isEmpty() || (onlyEnabled && !d.enabled)) continue;
        if (d.name.isEmpty()) d.name = d.ip;
        out << d;
    }
    return out;
}

// ---------------------------------------------------------------------------
// Настройки
// ---------------------------------------------------------------------------

void MS3D_Termobox::loadSettings()
{
    QSettings s(settingsPath(), QSettings::IniFormat);
    s.beginGroup("Termobox");
    m_interval = std::max(1, s.value("interval", m_interval).toInt());
    m_timeout = std::max(1, s.value("timeout", m_timeout).toInt());
    const QString dir = s.value("logDir", m_logDir).toString().trimmed();
    if (!dir.isEmpty()) m_logDir = dir;
    m_autoStart = s.value("autoStart", m_autoStart).toBool();
    m_comPort = s.value("comPort", m_comPort).toString();
    s.endGroup();
}

void MS3D_Termobox::saveSettings()
{
    QSettings s(settingsPath(), QSettings::IniFormat);
    s.clear();
    s.beginGroup("Termobox");
    s.setValue("interval", m_interval);
    s.setValue("timeout", m_timeout);
    s.setValue("logDir", m_logDir);
    s.setValue("autoStart", m_autoStart);
    s.setValue("comPort", m_comPort);
    s.endGroup();
    const QVector<DeviceRow> devs = tableDevices(false);
    s.beginWriteArray("Devices", devs.size());
    for (int i = 0; i < devs.size(); ++i) {
        s.setArrayIndex(i);
        s.setValue("name", devs[i].name);
        s.setValue("ip", devs[i].ip);
        s.setValue("enabled", devs[i].enabled);
        s.setValue("cameraIp", devs[i].cameraIp);
    }
    s.endArray();
    s.sync();
    if (s.status() != QSettings::NoError)
        addLog(tr("Не удалось сохранить настройки: %1").arg(QDir::toNativeSeparators(settingsPath())));
}

QString MS3D_Termobox::fullLogDir() const
{
    const QString dir = QDir::fromNativeSeparators(m_logDir);
    return QDir::isAbsolutePath(dir) ? QDir::cleanPath(dir)
                                     : QDir(MSCamera::appRootDir()).absoluteFilePath(dir);
}

void MS3D_Termobox::applySettings()
{
    if (!m_grid) return;
    // Открытый редактор ячейки: смена текущей ячейки записывает значение в таблицу
    if (QWidget* f = QApplication::focusWidget(); f && f != m_grid && m_grid->isAncestorOf(f)) {
        const QModelIndex cur = m_grid->currentIndex();
        m_grid->setCurrentIndex(QModelIndex());
        m_grid->setCurrentIndex(cur);
    }
    m_interval = m_intervalSpin->value();
    m_timeout = m_timeoutSpin->value();
    m_logDir = m_dirEdit->text().trimmed().isEmpty() ? QStringLiteral("data/termobox") : m_dirEdit->text().trimmed();
    m_autoStart = m_autoCheck->isChecked();

    // Имя идёт в имя файла
    {
        QSignalBlocker block(m_grid);
        for (int r = 0; r < m_grid->rowCount(); ++r)
            if (QTableWidgetItem* it = m_grid->item(r, ColName)) {
                const QString safe = safeFileName(it->text().trimmed());
                if (safe != it->text()) it->setText(safe);
            }
    }

    termobox::LoggerSettings ls;
    ls.intervalSec = m_interval;
    ls.timeoutSec = m_timeout;
    ls.logDir = QDir::toNativeSeparators(fullLogDir()).toStdString();
    m_logger->setSettings(ls);
    saveSettings();
}

// ---------------------------------------------------------------------------
// Сбор
// ---------------------------------------------------------------------------

void MS3D_Termobox::startCollect()
{
    if (isCollecting()) return;
    applySettings();

    // Список боксов логгера — по строкам таблицы (строка ↔ устройство)
    for (const termobox::DevicePtr& d : m_logger->devices())
        m_logger->removeDevice(d->name());
    m_rowDevices.clear();
    int active = 0;
    for (int r = 0; r < m_grid->rowCount(); ++r) {
        QString name = cellText(m_grid, r, ColName);
        const QString ip = cellText(m_grid, r, ColIp);
        const QTableWidgetItem* en = m_grid->item(r, ColEnabled);
        const bool enabled = !en || en->checkState() == Qt::Checked;
        if (ip.isEmpty() || name.isEmpty()) {
            m_rowDevices << termobox::DevicePtr();
            continue;
        }
        m_rowDevices << m_logger->addDevice(name.toStdString(), ip.toStdString(), enabled);
        if (enabled) ++active;
    }
    if (m_rowDevices.isEmpty() || std::all_of(m_rowDevices.begin(), m_rowDevices.end(),
                                      [](const termobox::DevicePtr& d) { return !d; })) {
        m_rowDevices.clear();
        warn(tr("Добавьте хотя бы одно устройство (имя и IP)."));
        return;
    }
    if (active == 0)
        addLog(tr("Нет включённых боксов (галочка «Вкл») — опрашивать нечего"));

    m_logger->start();
    setEditing(false);
}

void MS3D_Termobox::stopCollect()
{
    if (m_logger->running())
        m_logger->stop();
    setEditing(true);
}

void MS3D_Termobox::setEditing(bool on)
{
    if (!m_grid) return;
    m_startButton->setEnabled(on);
    m_stopButton->setEnabled(!on);
    m_addRowButton->setEnabled(on);
    m_removeRowButton->setEnabled(on);
    m_intervalSpin->setEnabled(on);
    m_timeoutSpin->setEnabled(on);
    m_dirEdit->setEnabled(on);
    m_browseButton->setEnabled(on);
    // Камеру можно выбрать и во время сбора; имя, IP и «Вкл» — только без сбора
    QSignalBlocker block(m_grid);
    for (int r = 0; r < m_grid->rowCount(); ++r) {
        if (QTableWidgetItem* en = m_grid->item(r, ColEnabled)) {
            Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
            if (on) f |= Qt::ItemIsUserCheckable;
            en->setFlags(f);
        }
        for (int c : { int(ColName), int(ColIp) })
            if (QTableWidgetItem* it = m_grid->item(r, c)) {
                Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
                if (on) f |= Qt::ItemIsEditable;
                it->setFlags(f);
            }
    }
    if (on) m_rowDevices.clear();
}

void MS3D_Termobox::setStatus(const termobox::DevicePtr& dev, bool ok, const termobox::Values& values)
{
    const int r = m_rowDevices.indexOf(dev);
    if (r < 0 || r >= m_grid->rowCount()) return;

    QTableWidgetItem* state = m_grid->item(r, ColState);
    state->setText(ok ? tr("OK %1").arg(QTime::currentTime().toString("HH:mm:ss")) : tr("нет связи"));
    state->setForeground(ok ? kOkColor : kErrColor);
    if (!ok) return;

    for (int i = 0; i < kValueCount; ++i) {
        const std::string key = kValueColumns[i].key;
        const auto it = values.find(key);
        QString v;
        if (it == values.end()) {
            v = QStringLiteral("—");
        } else {
            v = QString::fromStdString(it->second);
            if (key == "on") {
                v = (v == "1" || v == "true") ? tr("ВКЛ") : tr("ВЫКЛ");
            } else if (key == "fw" && v == "legacy") {
                v = tr("старая");
            } else if (key == "up") {
                bool okNum = false;
                const qint64 sec = v.toLongLong(&okNum);
                if (okNum)
                    v = (sec / 86400 > 0 ? tr("%1 д ").arg(sec / 86400) : QString())
                        + QString("%1:%2").arg(sec % 86400 / 3600, 2, 10, QChar('0'))
                                          .arg(sec % 3600 / 60, 2, 10, QChar('0'));
            }
        }
        m_grid->item(r, ColFirstValue + i)->setText(v);
        m_grid->item(r, ColFirstValue + i)->setData(Qt::UserRole,
            it == values.end() ? QString() : QString::fromStdString(it->second));
    }
    const int onCol = valueColumn("on");
    const auto on = values.find("on");
    if (on != values.end())
        m_grid->item(r, onCol)->setForeground((on->second == "1" || on->second == "true")
            ? kOkColor : kErrColor);

    if (m_grid->currentRow() == r) {
        if (m_setEdit->text().isEmpty()) onSelectDevice();
        refreshCameraButtons();
    }
}

// ---------------------------------------------------------------------------
// Управление по сети
// ---------------------------------------------------------------------------

termobox::DevicePtr MS3D_Termobox::selectedDevice() const
{
    const int r = m_grid->currentRow();
    if (r < 0) return termobox::DevicePtr();
    // Во время сбора — устройство логгера: оно знает тип прошивки
    if (r < m_rowDevices.size() && m_rowDevices[r])
        return m_rowDevices[r];
    const QString ip = cellText(m_grid, r, ColIp);
    if (ip.isEmpty()) return termobox::DevicePtr();
    QString name = cellText(m_grid, r, ColName);
    if (name.isEmpty()) name = ip;
    return std::make_shared<termobox::Device>(name.toStdString(), ip.toStdString(), m_timeoutSpin->value());
}

void MS3D_Termobox::onSelectDevice()
{
    const termobox::DevicePtr d = selectedDevice();
    if (!d) {
        m_selectedLabel->setText(tr("Выберите бокс в таблице"));
        return;
    }
    const int r = m_grid->currentRow();
    const QString ip = QString::fromStdString(d->ip());
    m_selectedLabel->setText(tr("Бокс: %1  (%2)").arg(QString::fromStdString(d->name()), ip));
    auto value = [&](const char* key) {
        const QString v = cellText(m_grid, r, valueColumn(key));
        return v == QStringLiteral("—") ? QString() : v;
    };
    m_setEdit->setText(value("c"));
    m_kpEdit->setText(value("kp"));
    m_kiEdit->setText(value("ki"));
    m_kdEdit->setText(value("kd"));
    m_netIpEdit->setText(ip.section(':', 0, 0));
    if (m_netGwEdit->text().isEmpty()) {
        const QStringList p = m_netIpEdit->text().split('.');
        if (p.size() == 4) m_netGwEdit->setText(QString("%1.%2.%3.1").arg(p[0], p[1], p[2]));
    }
    refreshCameraButtons();
}

void MS3D_Termobox::refreshCameraButtons()
{
    if (!m_heaterButton) return;
    const int r = m_grid->currentRow();
    auto raw = [&](const char* key) -> QString {
        const int c = valueColumn(key);
        if (c < 0) return QString();
        QTableWidgetItem* it = m_grid->item(r, c);
        return it ? it->data(Qt::UserRole).toString() : QString();
    };
    const bool heaterOn = raw("on") == QStringLiteral("1") || raw("on") == QStringLiteral("true");
    m_heaterButton->setText(heaterOn ? tr("ТЭН ВЫКЛ") : tr("ТЭН ВКЛ"));
    const bool camOn = raw("relay") == QStringLiteral("1") || raw("relay") == QStringLiteral("true");
    m_cameraButton->setText(camOn ? tr("Камера ВЫКЛ") : tr("Камера ВКЛ"));
}

void MS3D_Termobox::openSensorsDialog()
{
    const termobox::DevicePtr d = selectedDevice();
    if (!d) { warn(tr("Выберите бокс в таблице.")); return; }

    termobox::Values v;
    try {
        v = termobox::parseFlatJson(d->sensors());
    } catch (const std::exception& e) {
        warn(tr("Не удалось прочитать датчики: %1").arg(QString::fromUtf8(e.what())));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Датчики: %1").arg(QString::fromStdString(d->name())));
    auto* form = new QFormLayout(&dlg);

    struct Role { const char* key; const char* title; };
    const Role roles[] = { { "ten", QT_TR_NOOP("ТЭН") }, { "amb", QT_TR_NOOP("Окружающая") },
                           { "cam", QT_TR_NOOP("Объектив") }, { "box", QT_TR_NOOP("Корпус") } };
    QLineEdit* edits[4] = { nullptr, nullptr, nullptr, nullptr };
    for (int i = 0; i < 4; ++i) {
        edits[i] = new QLineEdit(QString::fromStdString(termobox::valueOf(v, roles[i].key)), &dlg);
        form->addRow(tr(roles[i].title) + ":", edits[i]);
    }

    QString found;
    int n = QString::fromStdString(termobox::valueOf(v, "count")).toInt();
    for (int i = 0; i < n && i < 16; ++i) {
        const QString a = QString::fromStdString(termobox::valueOf(v, "a" + std::to_string(i)));
        if (a.isEmpty()) continue;
        found += a + "   " + QString::fromStdString(termobox::valueOf(v, "t" + std::to_string(i))) +
                 " °C   " + QString::fromStdString(termobox::valueOf(v, "r" + std::to_string(i))) + "\n";
    }
    auto* list = new QPlainTextEdit(found, &dlg);
    list->setReadOnly(true);
    list->setFixedHeight(110);
    form->addRow(tr("Найдены на шине:"), list);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    auto* reset = buttons->addButton(tr("Сбросить к адресам из прошивки"), QDialogButtonBox::ResetRole);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(reset, &QPushButton::clicked, this, [this, d]() {
        runCommand(tr("Сброс датчиков"), true,
            [](termobox::Device& dev) { return dev.resetSensorRoles(); });
    });
    form->addRow(buttons);

    if (dlg.exec() != QDialog::Accepted) return;

    for (int i = 0; i < 4; ++i) {
        const QString role = QString::fromLatin1(roles[i].key);
        const QString addr = edits[i]->text().trimmed().toUpper();
        const QString old = QString::fromStdString(termobox::valueOf(v, roles[i].key)).toUpper();
        if (addr == old) continue;
        runCommand(tr("Датчик %1 = %2").arg(tr(roles[i].title), addr), true,
            [role, addr](termobox::Device& dev) {
                return dev.setSensorRole(role.toStdString(), addr.toStdString());
            });
    }
}

void MS3D_Termobox::runCommand(const QString& what, bool needV2,
    std::function<std::string(termobox::Device&)> cmd)
{
    const termobox::DevicePtr d = selectedDevice();
    if (!d) {
        warn(tr("Выберите бокс в таблице."));
        return;
    }
    if (needV2 && d->firmware() == termobox::Firmware::Legacy) {
        warn(tr("Эта команда есть только в прошивке 2.2. Прошейте бокс прошивкой из папки firmware/Termobox_v2.2."));
        return;
    }
    const QString prefix = QString("[%1] %2").arg(QString::fromStdString(d->name()), what);
    addLog(prefix + "...");
    std::shared_ptr<Sink> sink = m_sink;
    std::thread([sink, d, prefix, cmd]() {
        QString msg;
        try {
            const QString res = trimmed(cmd(*d));
            msg = prefix + ": " + (res.isEmpty() ? QStringLiteral("OK") : res);
        } catch (const std::exception& e) {
            msg = prefix + QObject::tr(": ОШИБКА ") + QString::fromStdString(e.what());
        }
        sink->post([msg](MS3D_Termobox* w) { w->addLog(msg); });
    }).detach();
}

void MS3D_Termobox::syncAllClocks()
{
    std::vector<termobox::DevicePtr> list;
    if (isCollecting()) {
        for (const termobox::DevicePtr& d : m_rowDevices)
            if (d && d->enabled()) list.push_back(d);
    } else {
        applySettings();
        for (const DeviceRow& r : tableDevices(true))
            list.push_back(std::make_shared<termobox::Device>(r.name.toStdString(), r.ip.toStdString(), m_timeout));
    }
    if (list.empty()) {
        warn(tr("В таблице нет включённых боксов."));
        return;
    }
    addLog(tr("Синхронизация часов на всех боксах (%1)...").arg(list.size()));
    std::shared_ptr<Sink> sink = m_sink;
    std::thread([sink, list]() {
        // Время берётся в момент отправки каждому боксу, чтобы задержки не копились
        const std::vector<termobox::CommandResult> res = termobox::syncTimeAll(list);
        for (const termobox::CommandResult& r : res) {
            const QString name = QString::fromStdString(r.device->name());
            const QString text = trimmed(r.text);
            const QString msg = r.ok
                ? QObject::tr("[%1] Синхронизация часов: %2").arg(name, text.isEmpty() ? "OK" : text)
                : QObject::tr("[%1] Синхронизация часов: ОШИБКА %2 (нужна прошивка v2 и связь)").arg(name, text);
            sink->post([msg](MS3D_Termobox* w) { w->addLog(msg); });
        }
    }).detach();
}

void MS3D_Termobox::changeIpOverNetwork()
{
    const termobox::DevicePtr d = selectedDevice();
    if (!d) {
        warn(tr("Выберите бокс в таблице."));
        return;
    }
    QString ip, gw, mask;
    if (!isIpv4(m_netIpEdit->text(), ip) || !isIpv4(m_netGwEdit->text(), gw) || !isIpv4(m_netMaskEdit->text(), mask)) {
        warn(tr("Проверьте IP, шлюз и маску (формат 192.168.121.101)."));
        return;
    }
    if (d->firmware() == termobox::Firmware::Legacy) {
        warn(tr("Эта команда есть только в прошивке 2.2. Прошейте бокс прошивкой из папки firmware/Termobox_v2.2."));
        return;
    }
    if (!confirm(tr("Бокс %1 получит IP %2 и перезагрузится.\n"
                    "Если ошибиться с адресом, бокс пропадёт из сети, и исправлять придётся по USB.\n"
                    "Продолжить?").arg(QString::fromStdString(d->name()), ip)))
        return;
    const std::string sIp = ip.toStdString(), sGw = gw.toStdString(), sMask = mask.toStdString();
    runCommand(tr("Смена IP на %1").arg(ip), true,
        [sIp, sGw, sMask](termobox::Device& dev) { return dev.setNetwork(sIp, sGw, sMask); });
    addLog(isCollecting()
        ? tr("После перезагрузки бокса остановите сбор и впишите новый IP в таблицу.")
        : tr("После перезагрузки бокса впишите новый IP в таблицу."));
}

// ---------------------------------------------------------------------------
// Вкладка USB
// ---------------------------------------------------------------------------

QWidget* MS3D_Termobox::buildUsbTab()
{
    auto* page = new QWidget(this);

    m_portCombo = new QComboBox(page);
    m_portCombo->setMinimumWidth(90);
    auto* bRefresh = btn(tr("Обновить"), page);
    m_connectButton = btn(tr("Подключить"), page);
    connect(bRefresh, &QPushButton::clicked, this, [this]() { refreshPorts(); });
    connect(m_connectButton, &QPushButton::clicked, this, [this]() { toggleSerial(); });

    auto* bStatus = btn(tr("Статус"), page);
    auto* bHelp = btn(tr("Справка"), page);
    auto* bOn = btn(tr("Регул. ВКЛ"), page);
    auto* bOff = btn(tr("Регул. ВЫКЛ"), page);
    auto* bTime = btn(tr("Время = ПК"), page);
    auto* bClear = btn(tr("Очистить"), page);
    connect(bStatus, &QPushButton::clicked, this, [this]() { sendSerial("status"); });
    connect(bHelp, &QPushButton::clicked, this, [this]() { sendSerial("help"); });
    connect(bOn, &QPushButton::clicked, this, [this]() { sendSerial("on"); });
    connect(bOff, &QPushButton::clicked, this, [this]() { sendSerial("off"); });
    connect(bTime, &QPushButton::clicked, this, [this]() {
        sendSerial("time " + QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss"));
    });

    m_usbIpEdit = new QLineEdit(page);
    m_usbGwEdit = new QLineEdit(page);
    m_usbMaskEdit = new QLineEdit("255.255.255.0", page);
    for (QLineEdit* e : { m_usbIpEdit, m_usbGwEdit, m_usbMaskEdit })
        e->setFixedWidth(105);
    connect(m_usbIpEdit, &QLineEdit::textChanged, this, [this](const QString& t) {
        const QStringList p = t.split('.');
        if (p.size() == 4 && m_usbGwEdit->text().isEmpty())
            m_usbGwEdit->setText(QString("%1.%2.%3.1").arg(p[0], p[1], p[2]));
    });
    auto* bIp = btn(tr("Записать IP в бокс"), page);
    connect(bIp, &QPushButton::clicked, this, [this]() {
        QString ip, gw, mask;
        if (!isIpv4(m_usbIpEdit->text(), ip) || !isIpv4(m_usbGwEdit->text(), gw) || !isIpv4(m_usbMaskEdit->text(), mask)) {
            warn(tr("Проверьте IP, шлюз и маску (формат 192.168.121.101)."));
            return;
        }
        sendSerial(QString("ip %1 %2 %3").arg(ip, gw, mask));
    });

    m_term = new QPlainTextEdit(page);
    m_term->setReadOnly(true);
    m_term->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_term->setMaximumBlockCount(10000);
    m_term->setFont(QFont("Consolas", 9));
    connect(bClear, &QPushButton::clicked, m_term, &QPlainTextEdit::clear);

    m_cmdEdit = new QLineEdit(page);
    m_cmdEdit->setMinimumWidth(400);
    auto* bSend = btn(tr("Отправить"), page);
    auto send = [this]() {
        sendSerial(m_cmdEdit->text());
        m_cmdEdit->clear();
    };
    connect(m_cmdEdit, &QLineEdit::returnPressed, this, send);
    connect(bSend, &QPushButton::clicked, this, send);

    auto* l = new QVBoxLayout(page);
    l->setContentsMargins(4, 4, 4, 4);
    l->addLayout(row({ lbl(tr("Порт:"), page), m_portCombo, bRefresh, m_connectButton,
        lbl(tr("Скорость 115200. Бокс подключается USB-кабелем к ПК."), page) }));
    l->addLayout(row({ bStatus, bHelp, bOn, bOff, bTime, bClear }));
    l->addLayout(row({ lbl(tr("Новый IP:"), page), m_usbIpEdit, lbl(tr("шлюз:"), page), m_usbGwEdit,
        lbl(tr("маска:"), page), m_usbMaskEdit, bIp, lbl(tr("(нужна прошивка v2)"), page) }));
    l->addWidget(m_term, 1);
    l->addLayout(row({ lbl(tr("Команда:"), page), m_cmdEdit, bSend,
        lbl(tr("например: set 1.5   pid 100 0.4 0   status"), page) }));

    m_serialTimer = new QTimer(this);
    m_serialTimer->setInterval(50);
    connect(m_serialTimer, &QTimer::timeout, this, &MS3D_Termobox::pollSerial);

    refreshPorts();
    return page;
}

void MS3D_Termobox::refreshPorts()
{
    const QString cur = m_portCombo->currentText().isEmpty() ? m_comPort : m_portCombo->currentText();
    m_portCombo->clear();
    for (const std::string& p : termobox::SerialPort::listPorts())
        m_portCombo->addItem(QString::fromStdString(p));
    const int idx = m_portCombo->findText(cur);
    if (idx >= 0) m_portCombo->setCurrentIndex(idx);
    else if (m_portCombo->count() > 0) m_portCombo->setCurrentIndex(m_portCombo->count() - 1);
}

void MS3D_Termobox::toggleSerial()
{
    if (m_serial.isOpen()) {
        closeSerial();
        return;
    }
    const QString name = m_portCombo->currentText();
    if (name.isEmpty()) {
        warn(tr("COM-порт не найден. Подключите бокс USB-кабелем и нажмите «Обновить»."));
        return;
    }
    try {
        m_serial.open(name.toStdString(), 115200);
    } catch (const std::exception& e) {
        warn(tr("Не удалось открыть %1: %2\nЗакройте Arduino IDE / монитор порта, если он открыт.")
                 .arg(name, QString::fromStdString(e.what())));
        return;
    }
    m_serialDecoder = QStringDecoder(QStringDecoder::Utf8);
    m_connectButton->setText(tr("Отключить"));
    m_portCombo->setEnabled(false);
    m_comPort = name;
    saveSettings();
    appendTerm(tr("--- подключено к %1 ---\n").arg(name));
    m_serialTimer->start();
    sendSerial("status");
}

void MS3D_Termobox::closeSerial()
{
    m_serialTimer->stop();
    m_serial.close();
    m_connectButton->setText(tr("Подключить"));
    m_portCombo->setEnabled(true);
    appendTerm(tr("--- отключено ---\n"));
}

void MS3D_Termobox::sendSerial(const QString& c)
{
    const QString cmd = c.trimmed();
    if (cmd.isEmpty()) return;
    if (!m_serial.isOpen()) {
        warn(tr("Сначала подключитесь к COM-порту."));
        return;
    }
    try {
        m_serial.sendLine(cmd.toStdString());
        appendTerm("> " + cmd + "\n");
    } catch (const std::exception& e) {
        appendTerm(tr("ОШИБКА отправки: %1\n").arg(QString::fromStdString(e.what())));
    }
}

void MS3D_Termobox::pollSerial()
{
    if (!m_serial.isOpen()) return;
    try {
        const std::string s = m_serial.read(0);   // не ждёт: отдаёт то, что пришло
        if (!s.empty())
            appendTerm(m_serialDecoder.decode(QByteArrayView(s.data(), qsizetype(s.size()))));
    } catch (const std::exception& e) {
        appendTerm(tr("ОШИБКА чтения: %1\n").arg(QString::fromStdString(e.what())));
        closeSerial();
    }
}

void MS3D_Termobox::appendTerm(const QString& s)
{
    QString t = s;
    t.replace("\r\n", "\n").replace('\r', '\n');
    QScrollBar* sb = m_term->verticalScrollBar();
    const bool atEnd = sb->value() == sb->maximum();
    m_term->moveCursor(QTextCursor::End);
    m_term->insertPlainText(t);
    if (atEnd) sb->setValue(sb->maximum());
}

// ---------------------------------------------------------------------------
// Журнал и комментарии
// ---------------------------------------------------------------------------

void MS3D_Termobox::addLog(const QString& msg)
{
    // Логгер пишет в program_log_<дата>.txt и возвращает строку с временем в appendLogLine
    m_logger->log(msg.toStdString());
}

void MS3D_Termobox::appendLogLine(const QString& line)
{
    if (m_log) m_log->appendPlainText(line);
}

void MS3D_Termobox::addNote()
{
    QString text = m_noteEdit->text().trimmed();
    text.replace('\r', ' ').replace('\n', ' ');
    if (text.isEmpty()) return;
    m_logger->addComment(text.toStdString());   // comments_<дата>.txt и журнал
    m_noteEdit->clear();
}

void MS3D_Termobox::warn(const QString& msg)
{
    QMessageBox::warning(this, windowTitle(), msg);
}

bool MS3D_Termobox::confirm(const QString& msg)
{
    return QMessageBox::question(this, windowTitle(), msg, QMessageBox::Yes | QMessageBox::No)
        == QMessageBox::Yes;
}

// ---------------------------------------------------------------------------
// Камеры в термобоксах и проверка температуры перед снимками мониторинга
// ---------------------------------------------------------------------------

void MS3D_Termobox::setCameraProvider(std::function<QVector<CameraChoice>()> provider)
{
    m_cameraProvider = std::move(provider);
}

bool MS3D_Termobox::hasBoxesWithCamera() const
{
    for (const DeviceRow& d : tableDevices(true))
        if (!d.cameraIp.isEmpty()) return true;
    return false;
}

void MS3D_Termobox::checkTemperatures(std::function<void(const QVector<TempReading>&)> done)
{
    std::vector<TempReading> boxes;
    for (const DeviceRow& d : tableDevices(true)) {
        if (d.cameraIp.isEmpty()) continue;
        TempReading r;
        r.boxName = d.name;
        r.boxIp = d.ip;
        r.cameraIp = d.cameraIp;
        boxes.push_back(r);
    }
    const int timeout = m_timeoutSpin ? m_timeoutSpin->value() : m_timeout;
    std::shared_ptr<Sink> sink = m_sink;
    std::thread([sink, boxes, timeout, done]() mutable {
        // Боксы — параллельно: недоступный не задерживает остальные дольше таймаута
        std::vector<std::thread> workers;
        for (size_t i = 0; i < boxes.size(); ++i) {
            TempReading* r = &boxes[i];
            workers.emplace_back([r, timeout]() {
                try {
                    termobox::Device dev(r->boxName.toStdString(), r->boxIp.toStdString(), timeout);
                    const termobox::Values v = dev.readStatus();
                    bool okC = false, okT = false;
                    r->setpoint = QString::fromStdString(termobox::valueOf(v, "c")).toDouble(&okC);
                    r->temperature = QString::fromStdString(termobox::valueOf(v, "t")).toDouble(&okT);
                    r->ok = okC && okT;
                    if (!r->ok) r->error = QObject::tr("в ответе нет уставки или T камеры");
                } catch (const std::exception& e) {
                    r->error = QString::fromStdString(e.what());
                }
            });
        }
        for (std::thread& t : workers) t.join();
        const QVector<TempReading> result(boxes.begin(), boxes.end());
        sink->post([result, done](MS3D_Termobox* w) {
            for (const TempReading& r : result)
                w->addLog(r.ok
                    ? tr("Проверка температуры: [%1] термобокс %2, камера %3: уставка %4 °C, T камеры %5 °C, "
                         "отклонение %6 °C").arg(r.boxName, r.boxIp, r.cameraIp, num(r.setpoint),
                             num(r.temperature), num(r.deviation()))
                    : tr("Проверка температуры: [%1] термобокс %2, камера %3: нет связи (%4)")
                         .arg(r.boxName, r.boxIp, r.cameraIp, r.error));
            if (done) done(result);
        });
    }).detach();
}

void MS3D_Termobox::alarm(QWidget* parent, const QString& title, const QString& text)
{
#ifdef _WIN32
    MessageBeep(MB_ICONEXCLAMATION);   // системный звук «Восклицание»
#else
    QApplication::beep();
#endif
    // Не модальное: мониторинг продолжается, окно остаётся до нажатия OK
    auto* box = new QMessageBox(QMessageBox::Warning, title, text, QMessageBox::Ok, parent);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setModal(false);
    box->show();
    box->raise();
    box->activateWindow();
}
