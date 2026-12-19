#include "main_window.hpp"
#include "about_dialog.hpp"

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
#include <QByteArray>

namespace jumbo64::ui {
namespace {

QString region_from_rom(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0x3E)
        return QObject::tr("Unknown");

    if (!file.seek(0x3E))
        return QObject::tr("Unknown");

    const char code = file.read(1).value(0);
    switch (code) {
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
    fullscreen_action_->setShortcut(Qt::Key_Alt | Qt::Key_Return);
    fullscreen_action_->setEnabled(false);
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
    bios_action->setEnabled(false);
    bios_action->setToolTip(tr("64DD BIOS launching is not implemented yet."));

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

    auto add_button = [toolbar](const QString& text, QStyle::StandardPixmap icon, const QObject* receiver, const char* slot) {
        auto* action = toolbar->addAction(system_icon(icon), text);
        QObject::connect(action, SIGNAL(triggered()), receiver, slot);
        return action;
    };

    auto* open = toolbar->addAction(system_icon(QStyle::SP_DialogOpenButton), tr("Open"));
    connect(open, &QAction::triggered, this, &MainWindow::open_game_file);
    auto* refresh = toolbar->addAction(system_icon(QStyle::SP_BrowserReload), tr("Refresh"));
    connect(refresh, &QAction::triggered, this, &MainWindow::refresh_game_list);
    toolbar->addSeparator();

    play_action_ = toolbar->addAction(system_icon(QStyle::SP_MediaPlay), tr("Play"));
    play_action_->setEnabled(false);
    connect(play_action_, &QAction::triggered, this, &MainWindow::play_selected_game);
    close_action_ = toolbar->addAction(system_icon(QStyle::SP_MediaStop), tr("Close"));
    close_action_->setEnabled(false);
    connect(close_action_, &QAction::triggered, this, [this] {
        statusBar()->showMessage(tr("No game is currently running"), 3000);
    });
    fullscreen_action_ = toolbar->addAction(system_icon(QStyle::SP_TitleBarMaxButton), tr("Fullscreen"));
    fullscreen_action_->setEnabled(false);
    screenshot_action_ = toolbar->addAction(system_icon(QStyle::SP_ComputerIcon), tr("Screenshot"));
    screenshot_action_->setEnabled(false);
    toolbar->addSeparator();

    auto* configuration = toolbar->addAction(system_icon(QStyle::SP_FileDialogDetailedView), tr("Config"));
    connect(configuration, &QAction::triggered, this, [this] { show_settings_dialog(tr("Configuration")); });
    auto* graphics = toolbar->addAction(system_icon(QStyle::SP_ComputerIcon), tr("Graphics"));
    connect(graphics, &QAction::triggered, this, [this] { show_settings_dialog(tr("Video Settings")); });
    auto* controllers = toolbar->addAction(system_icon(QStyle::SP_DesktopIcon), tr("Controllers"));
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
        game_table_->setItem(row, 2, new QTableWidgetItem(disk ? tr("64DD") : region_from_rom(path)));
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
    QMessageBox dialog(QMessageBox::Information, title,
        tr("%1 will be configured here as the corresponding emulator subsystem is implemented.").arg(title),
        QMessageBox::Ok, this);
    dialog.exec();
}

void MainWindow::show_credits() {
    AboutDialog dialog(this);
    dialog.exec();
}

} // namespace jumbo64::ui
