#include "main_window.hpp"
#include "about_dialog.hpp"
#include "settings_dialog.hpp"
#include "emulator.hpp"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QMessageBox>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>
#include <QMenu>
#include <QMenuBar>
#include <QStyle>
#include <QIcon>
#include <QKeySequence>
#include <QByteArray>
#include <QHash>
#include <QVector>
#include <QDate>
#include <QImageReader>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QProcess>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QUrl>
#include <QDateTime>
#include <QHBoxLayout>
#include <QTextCursor>
#include <QStringList>
#include <cstdint>
#include <exception>
#include <vector>
#include <utility>
#include <algorithm>
#include <array>

namespace jumbo64::ui {
namespace {

QString region_from_rom(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0x3E)
        return QObject::tr("Unknown");

    // The country byte is at 0x3E in canonical .z64 byte order.
    // .v64 swaps each 16-bit pair and .n64 reverses each 32-bit word.
    qint64 country_offset = 0x3E;
    if (!file.seek(0))
        return QObject::tr("Unknown");
    const QByteArray magic = file.read(4);
    if (magic == QByteArray::fromHex("37804012"))
        country_offset = 0x3F;
    else if (magic == QByteArray::fromHex("40123780"))
        country_offset = 0x3D;

    if (!file.seek(country_offset))
        return QObject::tr("Unknown");
    const QByteArray country_code = file.read(1);
    if (country_code.size() != 1)
        return QObject::tr("Unknown");

    switch (country_code.at(0)) {
    case 'B': return QStringLiteral("MPAL");
    case 'D': case 'F': case 'I': case 'P': case 'S': case 'X': case 'Y':
        return QStringLiteral("PAL");
    case 'J': case 'K': case 'U': case 'W':
        return QStringLiteral("NTSC");
    default: return QObject::tr("Unknown");
    }
}

bool is_disk_image(const QString& path) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    return suffix == QStringLiteral("ndd") || suffix == QStringLiteral("d64");
}

QString size_string(qint64 bytes) {
    return QStringLiteral("%1 MiB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 2);
}

QIcon system_icon(QStyle::StandardPixmap icon) {
    return QApplication::style()->standardIcon(icon);
}

QIcon daily_open_icon() {
    struct Candidate { QString path; quint64 weight; };
    static const QHash<QString, int> loosePricesUsd{
        {QStringLiteral("smb"), 40}, {QStringLiteral("mak"), 47},
        {QStringLiteral("bak"), 35}, {QStringLiteral("pos"), 30},
        {QStringLiteral("drm"), 30}, {QStringLiteral("mag"), 37},
        {QStringLiteral("mp2"), 45}, {QStringLiteral("mp3"), 50},
        {QStringLiteral("pam"), 82}, {QStringLiteral("meg"), 90},
        {QStringLiteral("str"), 410}
    };

    QStringList searchPaths{
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("data/openicon")),
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("../src/data/openicon"))
    };
#ifdef JUMBO64_OPENICON_SOURCE_DIR
    searchPaths.prepend(QString::fromUtf8(JUMBO64_OPENICON_SOURCE_DIR));
#endif

    QDir iconDirectory;
    for (const QString& path : searchPaths) {
        QDir candidate(path);
        if (candidate.exists()) { iconDirectory = candidate; break; }
    }
    if (!iconDirectory.exists())
        return QIcon(QStringLiteral(":/images/64.png"));

    const QStringList files = iconDirectory.entryList(
        {QStringLiteral("*.png"), QStringLiteral("*.PNG")}, QDir::Files, QDir::Name);
    QVector<Candidate> candidates;
    quint64 totalWeight = 0;
    for (const QString& file : files) {
        const QString path = iconDirectory.filePath(file);
        QImageReader reader(path);
        if (reader.size() != QSize(256, 256))
            continue;
        const QString code = QFileInfo(file).completeBaseName().toLower();
        const int price = loosePricesUsd.value(code, 50);
        // Inverse cartridge value: a $30 common cart gets about 13.7x
        // the weight of a $410 rarity cart.
        const quint64 weight = std::max<quint64>(1, 1000000ULL / static_cast<quint64>(price));
        candidates.push_back({path, weight});
        totalWeight += weight;
    }
    if (candidates.isEmpty() || totalWeight == 0)
        return QIcon(QStringLiteral(":/images/64.png"));

    // SplitMix64 gives a specified, platform-independent sequence.
    // YYYYMMDD UTC is the shared daily seed; no per-machine state is stored.
    const quint64 seed = QDateTime::currentDateTimeUtc().date().toString(QStringLiteral("yyyyMMdd")).toULongLong();
    quint64 state = seed + 0x9E3779B97F4A7C15ULL;
    quint64 random = state;
    random = (random ^ (random >> 30)) * 0xBF58476D1CE4E5B9ULL;
    random = (random ^ (random >> 27)) * 0x94D049BB133111EBULL;
    random ^= random >> 31;
    quint64 roll = random % totalWeight;
    for (const Candidate& candidate : candidates) {
        if (roll < candidate.weight)
            return QIcon(candidate.path);
        roll -= candidate.weight;
    }
    return QIcon(candidates.constLast().path);
}


class TestRomsDialog final : public QDialog {
public:
    explicit TestRomsDialog(QWidget* parent = nullptr) : QDialog(parent) {
        setWindowTitle(tr("Test ROMs"));
        resize(720, 480);

        auto* root = new QVBoxLayout(this);
        auto* selection = new QFormLayout;
        selected_file_ = new QLineEdit(default_test_executable(), this);
        auto* file_row = new QWidget(this);
        auto* file_layout = new QHBoxLayout(file_row);
        file_layout->setContentsMargins(0, 0, 0, 0);
        auto* browse = new QPushButton(tr("Browse..."), file_row);
        file_layout->addWidget(selected_file_, 1);
        file_layout->addWidget(browse);
        selection->addRow(tr("ROM / test executable:"), file_row);
        root->addLayout(selection);

        auto* hint = new QLabel(
            tr("Choose one Nintendo 64 cartridge image (.z64, .v64, .n64, .ndd, .d64) "
               "or a test executable (.exe). Executables are launched directly. "
               "Cartridge execution currently uses an experimental HLE boot path; graphics and full RCP execution are still in development."), this);
        hint->setWordWrap(true);
        root->addWidget(hint);

        output_ = new QPlainTextEdit(this);
        output_->setReadOnly(true);
        output_->setPlaceholderText(tr("Test output will appear here."));
        root->addWidget(output_, 1);

        auto* buttons = new QHBoxLayout;
        auto* close = new QPushButton(tr("Close"), this);
        open_log_ = new QPushButton(tr("Open Last Test Log"), this);
        auto* test = new QPushButton(tr("Test"), this);
        buttons->addWidget(close);
        buttons->addWidget(open_log_);
        buttons->addStretch();
        buttons->addWidget(test);
        root->addLayout(buttons);

        connect(close, &QPushButton::clicked, this, &QDialog::reject);
        connect(open_log_, &QPushButton::clicked, this, [this] {
            if (QFileInfo::exists(log_path()))
                QDesktopServices::openUrl(QUrl::fromLocalFile(log_path()));
        });
        connect(browse, &QPushButton::clicked, this, [this] {
#ifdef Q_OS_WIN
            const QString filters = tr("N64 cartridges and test executables (*.z64 *.v64 *.n64 *.ndd *.d64 *.exe);;Nintendo 64 cartridges (*.z64 *.v64 *.n64 *.ndd *.d64);;Executables (*.exe);;All files (*)");
#else
            const QString filters = tr("Nintendo 64 cartridges (*.z64 *.v64 *.n64 *.ndd *.d64);;Test executables (*);;All files (*)");
#endif
            const auto path = QFileDialog::getOpenFileName(
                this, tr("Choose ROM or Test Executable"), selected_file_->text(), filters);
            if (!path.isEmpty()) selected_file_->setText(path);
        });
        connect(test, &QPushButton::clicked, this, [this] { run_test(); });
        open_log_->setEnabled(QFileInfo::exists(log_path()));
    }

private:
    QLineEdit* selected_file_{};
    QPlainTextEdit* output_{};
    QPushButton* open_log_{};

    static QString log_path() {
        return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
               QStringLiteral("/logs/last-test.log");
    }

    static QString default_test_executable() {
#ifdef Q_OS_WIN
        const QString name = QStringLiteral("jumbo64_core_tests.exe");
#else
        const QString name = QStringLiteral("jumbo64_core_tests");
#endif
        const QString app = QCoreApplication::applicationDirPath();
        const QStringList candidates{
            app + QLatin1Char('/') + name,
            app + QStringLiteral("/../build/Release/") + name,
            app + QStringLiteral("/../build/Debug/") + name,
            app + QStringLiteral("/../build/") + name
        };
        for (const auto& candidate : candidates)
            if (QFileInfo::exists(candidate)) return QDir::cleanPath(candidate);
        return candidates.first();
    }

    void run_test() {
        const QString selected = QFileInfo(selected_file_->text().trimmed()).absoluteFilePath();
        const QString suffix = QFileInfo(selected).suffix().toLower();
        const bool is_rom = suffix == QStringLiteral("z64") || suffix == QStringLiteral("v64") ||
                            suffix == QStringLiteral("n64");
        const bool is_executable = suffix == QStringLiteral("exe") ||
                                   (QFileInfo(selected).isExecutable() && QFileInfo(selected).isFile());

        output_->clear();
        output_->appendPlainText(tr("Selected file: %1").arg(selected));

        QString report = QStringLiteral("Jumbo64 test run - %1\nSelected file: %2\n")
                             .arg(QDateTime::currentDateTime().toString(Qt::ISODate), selected);
        if (!QFileInfo(selected).isFile()) {
            report += QStringLiteral("ERROR: Selected file does not exist.\n");
            output_->appendPlainText(tr("ERROR: Selected file does not exist."));
            save_log(report);
            return;
        }

        if (is_rom) {
            QFile rom_file(selected);
            if (!rom_file.open(QIODevice::ReadOnly)) {
                report += QStringLiteral("ERROR: Could not read ROM: %1\n").arg(rom_file.errorString());
                output_->appendPlainText(tr("Could not read cartridge image: %1").arg(rom_file.errorString()));
                save_log(report);
                return;
            }

            const QByteArray rom_data = rom_file.readAll();
            std::vector<std::uint8_t> image(
                reinterpret_cast<const std::uint8_t*>(rom_data.constData()),
                reinterpret_cast<const std::uint8_t*>(rom_data.constData()) + rom_data.size());
            try {
                jumbo64::emulation::Emulator runtime;
                runtime.initialize();
                runtime.console().load_cartridge(std::move(image));
                const auto title = QString::fromLatin1(runtime.console().cartridge().title().c_str());
                runtime.console().boot_cartridge_hle();
                output_->appendPlainText(tr("Cartridge loaded: %1").arg(title));
                output_->appendPlainText(tr("Experimental HLE boot: copied second-stage boot image to RDRAM 0x400."));
                output_->appendPlainText(tr("Executing MIPS CPU..."));
                report += QStringLiteral("Cartridge: %1\nROM size: %2 bytes\n").arg(title).arg(rom_data.size());
                report += QStringLiteral("Boot mode: experimental HLE (PIF/CIC IPL3 bypassed)\n");
                constexpr std::uint64_t instruction_limit = 250000;
                std::uint64_t executed = 0;
                auto& cpu = runtime.console().cpu();
                while (executed < instruction_limit && cpu.step()) {
                    ++executed;
                    if ((executed & 0x3FFFu) == 0)
                        QCoreApplication::processEvents();
                }
                const auto pc = static_cast<qulonglong>(cpu.pc());
                const auto exception = static_cast<unsigned>(cpu.exception());
                const QString result = QStringLiteral(
                    "CPU instructions executed: %1\nPC: 0x%2\nException: %3\nCPU halted: %4\n")
                    .arg(static_cast<qulonglong>(executed))
                    .arg(pc, 16, 16, QLatin1Char('0'))
                    .arg(exception)
                    .arg(cpu.halted() ? tr("Yes") : tr("No"));
                report += result;
                report += executed == instruction_limit
                    ? QStringLiteral("Execution stopped at the instruction budget.\n")
                    : QStringLiteral("Execution stopped because the CPU halted or raised an exception.\n");
                output_->appendPlainText(result);
                output_->appendPlainText(executed == instruction_limit
                    ? tr("Reached the 250,000-instruction diagnostic budget.")
                    : tr("CPU stopped; inspect PC and exception above to identify the next missing boot feature."));
            } catch (const std::exception& error) {
                report += QStringLiteral("BOOT ERROR: %1\n").arg(QString::fromLocal8Bit(error.what()));
                output_->appendPlainText(tr("Cartridge boot failed: %1").arg(QString::fromLocal8Bit(error.what())));
            }
            save_log(report);
            return;
        }

        if (!is_executable) {
            report += QStringLiteral("NOT RUN: Choose a .z64, .v64 or .n64 cartridge image, or a test executable. 64DD disk boot is not implemented.\n");
            output_->appendPlainText(tr("Unsupported file type. Choose a .z64, .v64 or .n64 cartridge image, or a test executable. 64DD disk boot is not implemented."));
            save_log(report);
            return;
        }

        report += QStringLiteral("Executable: %1\n\n").arg(selected);
        output_->appendPlainText(tr("Running executable..."));
        QProcess process;
        process.setProgram(selected);
        process.setWorkingDirectory(QFileInfo(selected).absolutePath());
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start();
        if (!process.waitForStarted(5000)) {
            report += QStringLiteral("ERROR: %1\n").arg(process.errorString());
            output_->appendPlainText(tr("Could not start executable: %1").arg(process.errorString()));
            save_log(report);
            return;
        }

        while (process.state() != QProcess::NotRunning) {
            process.waitForReadyRead(100);
            const QByteArray chunk = process.readAll();
            if (!chunk.isEmpty()) {
                const QString text = QString::fromLocal8Bit(chunk);
                output_->moveCursor(QTextCursor::End);
                output_->insertPlainText(text);
                report += text;
                QCoreApplication::processEvents();
            }
        }
        const QByteArray remaining = process.readAll();
        if (!remaining.isEmpty()) {
            const QString text = QString::fromLocal8Bit(remaining);
            output_->moveCursor(QTextCursor::End);
            output_->insertPlainText(text);
            report += text;
        }

        const bool passed = process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
        report += QStringLiteral("\n\nResult: %1 (exit code %2)\n")
                      .arg(passed ? QStringLiteral("PASS") : QStringLiteral("FAIL"))
                      .arg(process.exitCode());
        output_->appendPlainText(passed ? tr("\nPASS - executable returned exit code 0.")
                                        : tr("\nFAIL - executable returned a non-zero exit code."));
        save_log(report);
    }

    void save_log(const QString& report) {
        const QString path = log_path();
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            file.write(report.toUtf8());
            file.close();
            open_log_->setEnabled(true);
            output_->appendPlainText(tr("\nLog saved to: %1").arg(QDir::toNativeSeparators(path)));
        } else {
            output_->appendPlainText(tr("\nCould not save test log: %1").arg(file.errorString()));
        }
    }
};

} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(tr("Jumbo64"));
    setWindowIcon(QIcon(":/images/j64.png"));
    resize(1180, 720);
    setMinimumSize(760, 480);

    QSettings settings;
    game_directory_ = settings.value(
        QStringLiteral("library/gameDirectory"),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/Jumbo64/Games")
    ).toString();

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    game_table_ = new QTableWidget(0, 5, central);
    game_table_->setHorizontalHeaderLabels({QString(), tr("Title"), tr("Region"), tr("Time Played"), tr("Size")});
    game_table_->verticalHeader()->hide();
    game_table_->setShowGrid(false);
    game_table_->setAlternatingRowColors(true);
    game_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    game_table_->setSelectionMode(QAbstractItemView::SingleSelection);
    game_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    game_table_->setIconSize(QSize(46, 46));
    game_table_->setSortingEnabled(true);
    game_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    game_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    game_table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    game_table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    game_table_->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    game_table_->setColumnWidth(0, 54);
    connect(game_table_, &QTableWidget::itemDoubleClicked, this, [this] { play_selected_game(); });
    connect(game_table_, &QTableWidget::itemSelectionChanged, this, [this] {
        const bool has_selection = !selected_game_path().isEmpty();
        play_action_->setEnabled(has_selection);
    });

    layout->addWidget(game_table_);
    setCentralWidget(central);

    build_menu_bar();
    build_tool_bar();
    statusBar()->showMessage(tr("No games loaded"));
    refresh_game_list();
}

void MainWindow::build_menu_bar() {
    auto* file_menu = menuBar()->addMenu(tr("&File"));
    auto* open_action = file_menu->addAction(system_icon(QStyle::SP_DialogOpenButton), tr("&Open..."));
    open_action->setShortcut(QKeySequence::Open);
    connect(open_action, &QAction::triggered, this, &MainWindow::open_game_file);

    auto* directory_action = file_menu->addAction(tr("Choose Game &Directory..."));
    connect(directory_action, &QAction::triggered, this, &MainWindow::choose_game_directory);
    auto* refresh_action = file_menu->addAction(tr("&Refresh"));
    refresh_action->setShortcut(QKeySequence::Refresh);
    connect(refresh_action, &QAction::triggered, this, &MainWindow::refresh_game_list);
    file_menu->addSeparator();
    auto* exit_action = file_menu->addAction(tr("E&xit"));
    exit_action->setShortcut(QKeySequence::Quit);
    connect(exit_action, &QAction::triggered, this, &QWidget::close);

    auto* emulation_menu = menuBar()->addMenu(tr("&Emulation"));
    play_action_ = emulation_menu->addAction(system_icon(QStyle::SP_MediaPlay), tr("&Play"));
    play_action_->setShortcut(Qt::Key_F10);
    play_action_->setEnabled(false);
    connect(play_action_, &QAction::triggered, this, &MainWindow::play_selected_game);

    close_action_ = emulation_menu->addAction(system_icon(QStyle::SP_MediaStop), tr("&Close"));
    close_action_->setEnabled(false);
    connect(close_action_, &QAction::triggered, this, [this] {
        statusBar()->showMessage(tr("No game is currently running"), 3000);
    });
    fullscreen_action_ = emulation_menu->addAction(tr("&Fullscreen"));
    fullscreen_action_->setEnabled(true);
    fullscreen_action_->setShortcut(Qt::Key_Alt | Qt::Key_Return);
    connect(fullscreen_action_, &QAction::triggered, this, [this] {
        isFullScreen() ? showNormal() : showFullScreen();
    });
    auto* fullscreen_f11 = new QAction(this);
    fullscreen_f11->setShortcut(Qt::Key_F11);
    addAction(fullscreen_f11);
    connect(fullscreen_f11, &QAction::triggered, this, [this] {
        isFullScreen() ? showNormal() : showFullScreen();
    });
    screenshot_action_ = emulation_menu->addAction(tr("Take &Screenshot"));
    screenshot_action_->setShortcut(Qt::Key_F9);
    screenshot_action_->setEnabled(false);

    auto* options_menu = menuBar()->addMenu(tr("&Options"));
    auto* config = options_menu->addAction(tr("&Configuration"));
    connect(config, &QAction::triggered, this, [this] { show_settings_dialog(tr("Configuration")); });
    auto* standard = options_menu->addAction(tr("&Standard Settings"));
    connect(standard, &QAction::triggered, this, [this] { show_settings_dialog(tr("Standard Settings")); });
    auto* video = options_menu->addAction(tr("&Video Settings"));
    connect(video, &QAction::triggered, this, [this] { show_settings_dialog(tr("Video Settings")); });
    auto* controller = options_menu->addAction(tr("&Controller Settings"));
    connect(controller, &QAction::triggered, this, [this] { show_settings_dialog(tr("Controller Settings")); });
    auto* audio = options_menu->addAction(tr("&Audio Settings"));
    connect(audio, &QAction::triggered, this, [this] { show_settings_dialog(tr("Audio Settings")); });

    auto* tools_menu = menuBar()->addMenu(tr("&Tools"));
    auto* bios_action = tools_menu->addAction(tr("Start 64DD BIOS"));
    connect(bios_action, &QAction::triggered, this, [this] {
        QMessageBox::information(this, tr("64DD BIOS"), tr("64DD BIOS launching is not implemented yet."));
    });
    tools_menu->addSeparator();
    auto* test_roms_action = tools_menu->addAction(tr("Test ROMs..."));
    connect(test_roms_action, &QAction::triggered, this, [this] {
        TestRomsDialog dialog(this);
        dialog.exec();
    });

    auto* about_menu = menuBar()->addMenu(tr("&About"));
    auto* credits_action = about_menu->addAction(tr("&Credits"));
    connect(credits_action, &QAction::triggered, this, &MainWindow::show_credits);
}

void MainWindow::build_tool_bar() {
    auto* toolbar = addToolBar(tr("Main Toolbar"));
    toolbar->setObjectName(QStringLiteral("mainToolbar"));
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    toolbar->setIconSize(QSize(26, 26));

    auto* open = toolbar->addAction(daily_open_icon(), tr("Open"));
    connect(open, &QAction::triggered, this, &MainWindow::open_game_file);
    auto* refresh = toolbar->addAction(QIcon(QStringLiteral(":/images/rest.png")), tr("Refresh"));
    connect(refresh, &QAction::triggered, this, &MainWindow::refresh_game_list);
    toolbar->addSeparator();

    toolbar->addAction(play_action_);
    toolbar->addAction(close_action_);
    toolbar->addAction(fullscreen_action_);
    toolbar->addAction(screenshot_action_);
    toolbar->addSeparator();

    auto* configuration = toolbar->addAction(QIcon(QStringLiteral(":/images/n64c.png")), tr("Config"));
    connect(configuration, &QAction::triggered, this, [this] { show_settings_dialog(tr("Configuration")); });
    auto* graphics = toolbar->addAction(QIcon(QStringLiteral(":/images/nrcp.png")), tr("Graphics"));
    connect(graphics, &QAction::triggered, this, [this] { show_settings_dialog(tr("Video Settings")); });
    auto* controllers = toolbar->addAction(QIcon(QStringLiteral(":/images/cont.png")), tr("Controllers"));
    connect(controllers, &QAction::triggered, this, [this] { show_settings_dialog(tr("Controller Settings")); });
}

QString MainWindow::selected_game_path() const {
    const auto selected = game_table_->selectionModel()->selectedRows();
    if (selected.isEmpty())
        return {};
    return game_table_->item(selected.first().row(), 1)->data(Qt::UserRole).toString();
}

void MainWindow::refresh_game_list() {
    game_table_->setSortingEnabled(false);
    game_table_->setRowCount(0);

    QDir directory(game_directory_);
    if (!directory.exists()) {
        statusBar()->showMessage(tr("Game directory does not exist: %1").arg(QDir::toNativeSeparators(game_directory_)));
        game_table_->setSortingEnabled(true);
        return;
    }

    const QStringList filters{
        QStringLiteral("*.z64"), QStringLiteral("*.v64"), QStringLiteral("*.n64"),
        QStringLiteral("*.ndd"), QStringLiteral("*.d64")
    };
    QDirIterator iterator(game_directory_, filters, QDir::Files, QDirIterator::Subdirectories);
    int count = 0;
    while (iterator.hasNext()) {
        const QString path = iterator.next();
        const QFileInfo info(path);
        const bool disk = is_disk_image(path);
        const QIcon icon(disk ? QStringLiteral(":/images/dd.png") : QStringLiteral(":/images/64.png"));
        const int row = game_table_->rowCount();
        game_table_->insertRow(row);
        game_table_->setRowHeight(row, 54);

        auto* image_item = new QTableWidgetItem(icon, QString());
        image_item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        game_table_->setItem(row, 0, image_item);

        auto* title_item = new QTableWidgetItem(info.completeBaseName());
        title_item->setData(Qt::UserRole, info.absoluteFilePath());
        game_table_->setItem(row, 1, title_item);
        game_table_->setItem(row, 2, new QTableWidgetItem(region_from_rom(path)));
        game_table_->setItem(row, 3, new QTableWidgetItem(QStringLiteral("0h 0m")));
        game_table_->setItem(row, 4, new QTableWidgetItem(size_string(info.size())));
        ++count;
    }

    game_table_->setSortingEnabled(true);
    statusBar()->showMessage(tr("%1 game(s) in your collection").arg(count));
}

void MainWindow::choose_game_directory() {
    const QString selected = QFileDialog::getExistingDirectory(this, tr("Choose Game Directory"), game_directory_);
    if (selected.isEmpty())
        return;
    game_directory_ = selected;
    QSettings settings;
    settings.setValue(QStringLiteral("library/gameDirectory"), game_directory_);
    refresh_game_list();
}

void MainWindow::open_game_file() {
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open Nintendo 64 Game"), game_directory_,
        tr("Nintendo 64 images (*.z64 *.v64 *.n64 *.ndd *.d64);;All files (*)"));
    if (path.isEmpty())
        return;

    const QFileInfo info(path);
    game_directory_ = info.absolutePath();
    QSettings settings;
    settings.setValue(QStringLiteral("library/gameDirectory"), game_directory_);
    refresh_game_list();

    for (int row = 0; row < game_table_->rowCount(); ++row) {
        if (game_table_->item(row, 1)->data(Qt::UserRole).toString() == info.absoluteFilePath()) {
            game_table_->selectRow(row);
            game_table_->scrollToItem(game_table_->item(row, 1));
            break;
        }
    }
    play_selected_game();
}

void MainWindow::play_selected_game() {
    const QString path = selected_game_path();
    if (path.isEmpty())
        return;

    QMessageBox::information(
        this, tr("Jumbo64"),
        tr("Selected game:\n%1\n\nThe game library and launch interface are in place, "
           "but N64 CPU and game execution are not implemented yet.").arg(QFileInfo(path).fileName()));
}

void MainWindow::show_settings_dialog(const QString& title) {
    QString page = QStringLiteral("Main");
    if (title.contains(QStringLiteral("Video"), Qt::CaseInsensitive) ||
        title.contains(QStringLiteral("Graphics"), Qt::CaseInsensitive))
        page = QStringLiteral("Graphics");
    else if (title.contains(QStringLiteral("Controller"), Qt::CaseInsensitive))
        page = QStringLiteral("Controllers");
    else if (title.contains(QStringLiteral("Audio"), Qt::CaseInsensitive))
        page = QStringLiteral("Audio");
    else if (title.contains(QStringLiteral("Configuration"), Qt::CaseInsensitive))
        page = QStringLiteral("Main");
    SettingsDialog dialog(page, this);
    dialog.exec();
}

void MainWindow::show_credits() {
    AboutDialog dialog(this);
    dialog.exec();
}

} // namespace jumbo64::ui
