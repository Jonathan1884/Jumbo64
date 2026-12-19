#include "settings_dialog.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QHeaderView>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QWidget>
#include <QPainter>
#include <QPixmap>
#include <QContextMenuEvent>
#include <QMenu>
#include <QDir>
#include <QFileDialog>
#include <QStandardPaths>
#include <QFileInfo>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QUrl>
#include <QColor>
#include <QPen>
#include <QRectF>
#include <algorithm>

namespace jumbo64::ui {
namespace {

QWidget* page_with_layout(QVBoxLayout*& layout) {
    auto* page = new QWidget;
    layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(10);
    return page;
}

QComboBox* combo(const QString& key, const QStringList& values,
                 const QString& fallback, QWidget* parent) {
    auto* widget = new QComboBox(parent);
    widget->setObjectName(key);
    widget->addItems(values);
    const int index = widget->findText(fallback);
    widget->setCurrentIndex(index >= 0 ? index : 0);
    QSettings settings;
    widget->setCurrentText(settings.value(QStringLiteral("settings/") + key, fallback).toString());
    return widget;
}

QCheckBox* check(const QString& key, const QString& label, bool fallback, QWidget* parent) {
    auto* widget = new QCheckBox(label, parent);
    widget->setObjectName(key);
    QSettings settings;
    widget->setChecked(settings.value(QStringLiteral("settings/") + key, fallback).toBool());
    return widget;
}

QSpinBox* spin(const QString& key, int minimum, int maximum, int fallback,
               const QString& suffix, QWidget* parent) {
    auto* widget = new QSpinBox(parent);
    widget->setObjectName(key);
    widget->setRange(minimum, maximum);
    widget->setValue(fallback);
    widget->setSuffix(suffix);
    QSettings settings;
    widget->setValue(settings.value(QStringLiteral("settings/") + key, fallback).toInt());
    return widget;
}

QSlider* slider(const QString& key, int minimum, int maximum, int fallback, QWidget* parent) {
    auto* widget = new QSlider(Qt::Horizontal, parent);
    widget->setObjectName(key);
    widget->setRange(minimum, maximum);
    widget->setValue(fallback);
    QSettings settings;
    widget->setValue(settings.value(QStringLiteral("settings/") + key, fallback).toInt());
    return widget;
}

void add_note(QVBoxLayout* layout, const QString& text) {
    auto* label = new QLabel(text);
    label->setWordWrap(true);
    label->setStyleSheet(QStringLiteral("color: palette(mid);"));
    layout->addWidget(label);
}

void add_form_row(QFormLayout* form, const QString& label, QWidget* control) {
    form->addRow(label, control);
}

class MappingEditor final : public QLineEdit {
public:
    explicit MappingEditor(QWidget* parent = nullptr) : QLineEdit(parent) {
        setPlaceholderText(QObject::tr("Right-click to assign an input expression"));
        setContextMenuPolicy(Qt::DefaultContextMenu);
    }
protected:
    void contextMenuEvent(QContextMenuEvent* event) override {
        QMenu menu(this);
        auto* assign = menu.addAction(QObject::tr("Configure input expression..."));
        if (menu.exec(event->globalPos()) == assign) {
            QDialog dialog(this);
            dialog.setWindowTitle(QObject::tr("Input Mapping"));
            dialog.resize(620, 430);
            auto* root = new QVBoxLayout(&dialog);
            auto* deviceRow = new QHBoxLayout;
            auto* device = new QComboBox(&dialog);
            device->addItems({QObject::tr("Keyboard"), QObject::tr("Mouse"),
                              QObject::tr("Gamepad 1"), QObject::tr("Gamepad 2"),
                              QObject::tr("Gamepad 3"), QObject::tr("Gamepad 4")});
            deviceRow->addWidget(new QLabel(QObject::tr("Device:"), &dialog));
            deviceRow->addWidget(device, 1);
            root->addLayout(deviceRow);

            auto* inputs = new QTreeWidget(&dialog);
            inputs->setColumnCount(2);
            inputs->setHeaderLabels({QObject::tr("Available input"), QObject::tr("Live value")});
            inputs->header()->setSectionResizeMode(0, QHeaderView::Stretch);
            inputs->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
            inputs->setMinimumWidth(440);
            struct InputChoice { const char* label; const char* kind; };
            const InputChoice choices[]{
                {"A", "gamepad"}, {"B", "gamepad"}, {"X", "gamepad"}, {"Y", "gamepad"},
                {"Start", "gamepad"}, {"Z trigger", "gamepad"}, {"L shoulder", "gamepad"},
                {"R shoulder", "gamepad"}, {"D-pad Up", "gamepad"}, {"D-pad Down", "gamepad"},
                {"D-pad Left", "gamepad"}, {"D-pad Right", "gamepad"},
                {"Left Stick X-", "gamepad"}, {"Left Stick X+", "gamepad"},
                {"Left Stick Y-", "gamepad"}, {"Left Stick Y+", "gamepad"},
                {"Right Stick X-", "gamepad"}, {"Right Stick X+", "gamepad"},
                {"Right Stick Y-", "gamepad"}, {"Right Stick Y+", "gamepad"},
                {"Left Trigger", "gamepad"}, {"Right Trigger", "gamepad"},
                {"Mouse Left", "mouse"}, {"Mouse Right", "mouse"},
                {"Mouse Middle", "mouse"}, {"Keyboard: Enter", "keyboard"},
                {"Keyboard: Space", "keyboard"}, {"Keyboard: W", "keyboard"},
                {"Keyboard: A", "keyboard"}, {"Keyboard: S", "keyboard"},
                {"Keyboard: D", "keyboard"}, {"Keyboard: Up", "keyboard"},
                {"Keyboard: Down", "keyboard"}, {"Keyboard: Left", "keyboard"},
                {"Keyboard: Right", "keyboard"}
            };
            for (const auto& choice : choices) {
                auto* item = new QTreeWidgetItem(inputs, {QString::fromLatin1(choice.label), QString()});
                item->setData(0, Qt::UserRole, QString::fromLatin1(choice.kind));
                auto* bar = new QProgressBar(inputs);
                bar->setRange(0, 100);
                bar->setValue(0);
                bar->setFormat(QStringLiteral("0.00"));
                bar->setMaximumWidth(150);
                inputs->setItemWidget(item, 1, bar);
            }
            QObject::connect(device, &QComboBox::currentTextChanged, inputs, [=](const QString& selected) {
                const QString kind = selected == QObject::tr("Keyboard") ? QStringLiteral("keyboard") :
                                     selected == QObject::tr("Mouse") ? QStringLiteral("mouse") :
                                     QStringLiteral("gamepad");
                for (int i = 0; i < inputs->topLevelItemCount(); ++i) {
                    auto* item = inputs->topLevelItem(i);
                    item->setHidden(item->data(0, Qt::UserRole).toString() != kind);
                }
            });
            device->setCurrentIndex(0);
            for (int i = 0; i < inputs->topLevelItemCount(); ++i)
                inputs->topLevelItem(i)->setHidden(
                    inputs->topLevelItem(i)->data(0, Qt::UserRole).toString() != QStringLiteral("keyboard"));
            root->addWidget(inputs, 1);
            add_note(root, QObject::tr("Input levels are shown as 0.00 until a live input backend is connected. "
                                       "Digital inputs are 0 or 1; analog inputs use a normalized 0–1 range."));
            auto* expression = new QLineEdit(this->text(), &dialog);
            expression->setPlaceholderText(QObject::tr("Input expression"));
            root->addWidget(expression);
            auto* insertRow = new QHBoxLayout;
            auto* insert = new QPushButton(QObject::tr("Insert input"), &dialog);
            auto* op = new QComboBox(&dialog);
            op->addItems({"AND", "OR", "NOR", "XOR", "NAND"});
            auto* insertOp = new QPushButton(QObject::tr("Insert operator"), &dialog);
            insertRow->addWidget(insert);
            insertRow->addWidget(op);
            insertRow->addWidget(insertOp);
            root->addLayout(insertRow);
            QObject::connect(insert, &QPushButton::clicked, &dialog, [&] {
                if (!inputs->currentItem()) return;
                const QString value = inputs->currentItem()->text(0);
                if (!expression->text().isEmpty()) expression->insert(QStringLiteral(" "));
                expression->insert(value);
            });
            QObject::connect(insertOp, &QPushButton::clicked, &dialog, [&] {
                if (!expression->text().isEmpty()) expression->insert(QStringLiteral(" "));
                expression->insert(op->currentText());
                expression->insert(QStringLiteral(" "));
            });
            auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
            root->addWidget(buttons);
            QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
            QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            if (dialog.exec() == QDialog::Accepted)
                setText(expression->text());
        }
    }
};

QPixmap controller_art() {
    QPixmap pixmap(240, 125);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(115, 125, 140), 3));
    p.setBrush(QColor(70, 80, 96, 35));
    p.drawRoundedRect(QRectF(20, 28, 200, 72), 28, 28);
    p.setBrush(QColor(115, 125, 140));
    p.drawEllipse(QPointF(72, 63), 8, 8);
    p.drawEllipse(QPointF(72, 63), 3, 3);
    p.drawEllipse(QPointF(168, 53), 6, 6);
    p.drawEllipse(QPointF(185, 68), 6, 6);
    p.drawEllipse(QPointF(151, 68), 6, 6);
    p.drawEllipse(QPointF(168, 83), 6, 6);
    p.setPen(QPen(QColor(115, 125, 140), 5, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(43, 63), QPointF(101, 63));
    p.drawLine(QPointF(72, 34), QPointF(72, 92));
    return pixmap;
}

QWidget* controller_page(int index, QWidget* parent = nullptr) {
    auto* page = new QWidget(parent);
    auto* root = new QVBoxLayout(page);
    if (index == 0) {
        auto* form = new QFormLayout;
        form->addRow(QObject::tr("Primary input API"), combo("input/api", {
            "Standard Keyboard + Mouse", "XInput", "DirectInput", "SDL"
        }, "Standard Keyboard + Mouse", page));
        form->addRow(QObject::tr("Controller extension"), combo("input/extension", {
            "None", "Rumble Pak", "Controller Pak", "Transfer Pak", "Memory Pak"
        }, "None", page));
        root->addLayout(form);
        root->addWidget(check("input/keyboard_misc", QObject::tr("Allow keyboard/mouse as secondary miscellaneous input"), true, page));
        add_note(root, QObject::tr("Keyboard + Mouse can remain available for shortcuts and auxiliary bindings even when a gamepad API is primary."));
    } else {
        auto* art = new QLabel(page);
        art->setPixmap(controller_art());
        art->setAlignment(Qt::AlignCenter);
        root->addWidget(art);
        auto* deviceForm = new QFormLayout;
        deviceForm->addRow(QObject::tr("Device"), combo(QStringLiteral("controller/%1/device").arg(index), {
            "Auto", "Keyboard", "XInput device", "DirectInput device", "SDL game controller"
        }, "Auto", page));
        root->addLayout(deviceForm);
        auto* mappings = new QGroupBox(QObject::tr("Button and axis mappings"), page);
        auto* grid = new QFormLayout(mappings);
        const QStringList names{"A", "B", "Start", "Z trigger", "L shoulder", "R shoulder",
                                "D-pad", "C buttons", "Analog stick X", "Analog stick Y"};
        for (const auto& name : names) {
            auto* input = new MappingEditor(mappings);
            input->setObjectName(QStringLiteral("controller/%1/%2").arg(index).arg(name));
            QSettings settings;
            input->setText(settings.value(QStringLiteral("settings/") + input->objectName()).toString());
            grid->addRow(name, input);
        }
        root->addWidget(mappings);
        add_note(root, QObject::tr("Analog trigger activation threshold: greater than 0.90. Joystick direction capture threshold: greater than 0.85. "
                                   "Cardinal and diagonal sectors are divided evenly; Y− is up, Y+ down, X+ right and X− left. "
                                   "Live device polling and mapping capture are not connected yet."));
        root->addStretch();
    }
    return page;
}

} // namespace

SettingsDialog::SettingsDialog(const QString& initialPage, QWidget* parent) : QDialog(parent) {
    setWindowTitle(tr("Jumbo64 Settings"));
    resize(920, 650);
    setMinimumSize(760, 520);

    auto* root = new QVBoxLayout(this);
    auto* content = new QHBoxLayout;
    navigation_ = new QTreeWidget(this);
    navigation_->setHeaderHidden(true);
    navigation_->setMinimumWidth(190);
    navigation_->setMaximumWidth(240);
    pages_ = new QStackedWidget(this);
    content->addWidget(navigation_);
    content->addWidget(pages_, 1);
    root->addLayout(content, 1);

    auto* main = new QTreeWidgetItem(navigation_, {tr("Main")});
    auto* emulation = new QTreeWidgetItem(navigation_, {tr("Emulation")});
    emulation->setData(0, Qt::UserRole, -1);
    auto* cpu = new QTreeWidgetItem(navigation_, {tr("CPU")});
    auto* graphics = new QTreeWidgetItem(navigation_, {tr("Graphics")});
    auto* controllers = new QTreeWidgetItem(navigation_, {tr("Controllers")});
    auto* interface = new QTreeWidgetItem(navigation_, {tr("Interface")});
    auto* audio = new QTreeWidgetItem(navigation_, {tr("Audio")});
    auto* paths = new QTreeWidgetItem(navigation_, {tr("Paths")});
    auto* n64 = new QTreeWidgetItem(emulation, {tr("N64")});
    auto* advanced = new QTreeWidgetItem(emulation, {tr("Advanced")});
    navigation_->expandAll();

    QVBoxLayout* layout = nullptr;
    auto* mainPage = page_with_layout(layout);
    auto* mainForm = new QFormLayout;
    add_form_row(mainForm, tr("Console language"), combo("main/language",
        {"System", "English", "French", "German", "Spanish", "Japanese", "Chinese"}, "System", mainPage));
    add_form_row(mainForm, tr("Confirm actions"), combo("main/confirm", {"Always", "On destructive actions", "Never"}, "On destructive actions", mainPage));
    layout->addLayout(mainForm);
    layout->addWidget(check("main/auto_update", tr("Check for updates at startup"), true, mainPage));
    layout->addWidget(check("main/confirm_exit", tr("Confirm before exiting while a game is running"), true, mainPage));
    add_note(layout, tr("General application preferences."));
    layout->addStretch();
    add_page("Main", tr("Main"), mainPage, main);

    auto* n64Page = page_with_layout(layout);
    auto* n64Tabs = new QTabWidget(n64Page);
    auto* n64General = new QWidget(n64Tabs);
    auto* n64Form = new QFormLayout(n64General);
    add_form_row(n64Form, tr("Forced accessory"), combo("n64/forced_addon",
        {"Auto / Game default", "None", "64DD", "Wide-Boy 64 AGB", "Wide-Boy 64 CGB"}, "Auto / Game default", n64General));
    add_form_row(n64Form, tr("Forced region"), combo("n64/region",
        {"Auto", "NTSC", "PAL", "MPAL"}, "Auto", n64General));
    add_form_row(n64Form, tr("Forced frame rate"), combo("n64/fps",
        {"Auto", "50 Hz", "59.94 Hz", "60 Hz"}, "Auto", n64General));
    n64Tabs->addTab(n64General, tr("N64"));
    auto* n64Advanced = new QWidget(n64Tabs);
    auto* advancedForm = new QFormLayout(n64Advanced);
    advancedForm->addRow(tr("Native RDRAM"), combo("memory/native", {"4 MiB", "8 MiB", "16 MiB", "32 MiB", "64 MiB"}, "4 MiB", n64Advanced));
    advancedForm->addRow(tr("64DD expansion RAM"), combo("memory/dd", {"None", "4 MiB", "8 MiB", "16 MiB", "32 MiB"}, "None", n64Advanced));
    advancedForm->addRow(tr("64DD VRAM"), combo("memory/dd_vram", {"None", "1 MiB", "2 MiB", "4 MiB", "8 MiB"}, "None", n64Advanced));
    advancedForm->addRow(tr("SP DMEM / IMEM"), combo("memory/sp", {"4 KiB each", "8 KiB each (debug)"}, "4 KiB each", n64Advanced));
    advancedForm->addRow(tr("VBI frequency"), slider("timing/vbi", 40, 75, 60, n64Advanced));
    n64Tabs->addTab(n64Advanced, tr("Advanced"));
    layout->addWidget(n64Tabs);
    add_note(layout, tr("Forced accessories override game-detected hardware. Memory-size and VBI controls are saved as preferences; runtime memory resizing and timing reconfiguration are not wired to the emulation core yet."));
    add_page("N64", tr("N64"), n64Page, emulation);
    add_page("Advanced", tr("Advanced"), n64Page, emulation);

    auto* cpuPage = page_with_layout(layout);
    auto* cpuForm = new QFormLayout;
    add_form_row(cpuForm, tr("CPU engine"), combo("cpu/engine",
        {"Interpreter", "Cached Interpreter", "JIT Recompiler"}, "Interpreter", cpuPage));
    add_form_row(cpuForm, tr("JIT code cache"), combo("cpu/jit_cache",
        {"8 MiB", "10 MiB", "12 MiB", "14 MiB", "16 MiB", "18 MiB", "20 MiB", "22 MiB",
         "24 MiB", "26 MiB", "28 MiB", "30 MiB", "32 MiB", "34 MiB", "36 MiB", "38 MiB",
         "40 MiB", "42 MiB", "44 MiB", "46 MiB", "48 MiB", "50 MiB", "52 MiB", "54 MiB",
         "56 MiB", "58 MiB", "60 MiB", "62 MiB", "64 MiB", "66 MiB", "68 MiB", "70 MiB", "72 MiB"},
        "48 MiB", cpuPage));
    add_form_row(cpuForm, tr("CPU clock multiplier"), combo("cpu/clock",
        {"1.0× (Native)", "1.25×", "1.5×", "2.0×", "3.0×", "4.0×"}, "1.0× (Native)", cpuPage));
    add_form_row(cpuForm, tr("I-cache size"), combo("cpu/icache", {"4 KiB", "8 KiB", "16 KiB", "32 KiB"}, "16 KiB", cpuPage));
    add_form_row(cpuForm, tr("D-cache size"), combo("cpu/dcache", {"2 KiB", "4 KiB", "8 KiB", "16 KiB", "32 KiB"}, "8 KiB", cpuPage));
    layout->addLayout(cpuForm);
    layout->addWidget(check("cpu/fast_boot", tr("Skip boot animation / use HLE boot when available"), false, cpuPage));
    layout->addWidget(check("cpu/idle_skip", tr("Idle-loop detection"), true, cpuPage));
    layout->addWidget(check("cpu/delay_slot_opt", tr("Optimize branch-delay handling"), false, cpuPage));
    layout->addWidget(check("cpu/unsafe", tr("Allow experimental performance shortcuts"), false, cpuPage));
    add_note(layout, tr("The interpreter is currently the only implemented execution engine. Cached Interpreter and JIT Recompiler are selectable UI targets, but native code generation is not yet implemented."));
    layout->addStretch();
    add_page("CPU", tr("CPU"), cpuPage, cpu);

    auto* graphicsPage = page_with_layout(layout);
    auto* graphicsForm = new QFormLayout;
    add_form_row(graphicsForm, tr("Internal resolution"), combo("graphics/resolution",
        {"0.25× Native", "0.5× Native", "0.75× Native", "1× Native", "2× Native", "3× Native",
         "4× Native", "5× Native", "6× Native", "7× Native", "8× Native"}, "1× Native", graphicsPage));
    add_form_row(graphicsForm, tr("Frontend renderer"), combo("graphics/renderer",
        {"Auto", "Null", "OpenGL", "GLSL", "Vulkan", "Direct3D 11", "Metal"}, "Auto", graphicsPage));
    add_form_row(graphicsForm, tr("Graphics adapter"), combo("graphics/adapter",
        {"Auto", "Integrated GPU", "Discrete GPU", "Null adapter"}, "Auto", graphicsPage));
    add_form_row(graphicsForm, tr("Aspect ratio"), combo("graphics/aspect",
        {"Auto / Game default", "4:3", "16:9", "16:10", "21:9", "Stretch"}, "Auto / Game default", graphicsPage));
    add_form_row(graphicsForm, tr("Post-processing"), combo("graphics/effect",
        {"None", "Sepia", "Black & White", "HDR", "Bloom", "Invert colors", "Swap red / blue", "Swap red / green"}, "None", graphicsPage));
    layout->addLayout(graphicsForm);
    layout->addWidget(check("graphics/vsync", tr("Vertical synchronization (VSync)"), true, graphicsPage));
    layout->addWidget(check("graphics/fullscreen", tr("Start in fullscreen"), false, graphicsPage));
    add_note(layout, tr("The current RDP can process basic fill commands, but there is no VI scanout or renderer backend yet. These graphics choices are stored for the future renderer."));
    layout->addStretch();
    add_page("Graphics", tr("Graphics"), graphicsPage, graphics);

    auto* controllerTabs = new QTabWidget;
    controllerTabs->addTab(controller_page(0, controllerTabs), tr("Main"));
    for (int i = 1; i <= 4; ++i)
        controllerTabs->addTab(controller_page(i, controllerTabs), tr("Controller %1").arg(i));
    auto* controllerPage = page_with_layout(layout);
    layout->addWidget(controllerTabs);
    add_note(layout, tr("Controller profile storage will be located in the extras/controllers directory. Device APIs and live axis polling are not connected yet."));
    add_page("Controllers", tr("Controllers"), controllerPage, controllers);

    auto* interfacePage = page_with_layout(layout);
    auto* interfaceForm = new QFormLayout;
    add_form_row(interfaceForm, tr("Theme"), combo("interface/theme", {"System", "Dark", "Light", "Classic"}, "System", interfacePage));
    add_form_row(interfaceForm, tr("Button style"), combo("interface/style", {"System", "Modern", "Flat", "Classic"}, "System", interfacePage));
    add_form_row(interfaceForm, tr("Language"), combo("interface/language",
        {"System", "English", "French", "German", "Spanish", "Japanese", "Chinese"}, "System", interfacePage));
    layout->addLayout(interfaceForm);
    add_note(layout, tr("Theme and style selections are saved. Live palette and translation switching will be added separately."));
    layout->addStretch();
    add_page("Interface", tr("Interface"), interfacePage, interface);

    auto* audioPage = page_with_layout(layout);
    auto* audioForm = new QFormLayout;
    add_form_row(audioForm, tr("Frontend sample rate"), combo("audio/frontend_rate",
        {"22050 Hz", "44100 Hz", "48000 Hz", "96000 Hz"}, "44100 Hz", audioPage));
    add_form_row(audioForm, tr("Emulated N64 audio rate"), combo("audio/backend_rate",
        {"Default", "22050 Hz", "44100 Hz", "48000 Hz"}, "Default", audioPage));
    layout->addLayout(audioForm);
    add_note(layout, tr("The backend rate stays on Default to follow game-driven N64 audio timing unless explicitly overridden. Audio output configuration is not connected yet."));
    layout->addStretch();
    add_page("Audio", tr("Audio"), audioPage, audio);

    auto* pathsPage = page_with_layout(layout);
    auto* pathForm = new QFormLayout;
    auto* gameDirs = new QLineEdit(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/Jumbo64/Games", pathsPage);
    gameDirs->setObjectName("paths/game_directories");
    QSettings settings;
    gameDirs->setText(settings.value("settings/paths/game_directories", gameDirs->text()).toString());
    pathForm->addRow(tr("Game directories"), gameDirs);
    layout->addLayout(pathForm);
    auto* pathButtons = new QHBoxLayout;
    auto* browse = new QPushButton(tr("Add directory..."), pathsPage);
    auto* remove = new QPushButton(tr("Remove directory"), pathsPage);
    pathButtons->addWidget(browse);
    pathButtons->addWidget(remove);
    pathButtons->addStretch();
    layout->addLayout(pathButtons);
    auto* directoryList = new QListWidget(pathsPage);
    directoryList->addItems(gameDirs->text().split(';', Qt::SkipEmptyParts));
    layout->addWidget(directoryList, 1);
    QObject::connect(browse, &QPushButton::clicked, pathsPage, [=] {
        const auto dir = QFileDialog::getExistingDirectory(pathsPage, tr("Add Game Directory"));
        if (!dir.isEmpty() && directoryList->findItems(dir, Qt::MatchExactly).isEmpty()) {
            directoryList->addItem(dir);
            QStringList dirs;
            for (int i = 0; i < directoryList->count(); ++i) dirs << directoryList->item(i)->text();
            gameDirs->setText(dirs.join(';'));
        }
    });
    QObject::connect(remove, &QPushButton::clicked, pathsPage, [=] {
        delete directoryList->takeItem(directoryList->currentRow());
        QStringList dirs;
        for (int i = 0; i < directoryList->count(); ++i) dirs << directoryList->item(i)->text();
        gameDirs->setText(dirs.join(';'));
    });
    auto* dataButtons = new QHBoxLayout;
    for (const auto& name : {tr("Open saves folder"), tr("Open save states folder"), tr("Open screenshots folder")}) {
        auto* button = new QPushButton(name, pathsPage);
        dataButtons->addWidget(button);
        QObject::connect(button, &QPushButton::clicked, pathsPage, [=] {
            const QString folder = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
                (name.contains("states") ? "/states" : name.contains("screenshots") ? "/screenshots" : "/saves");
            QDir().mkpath(folder);
            QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
        });
    }
    layout->addLayout(dataButtons);
    add_note(layout, tr("Deleting save data is intentionally not exposed as a one-click action yet."));
    add_page("Paths", tr("Paths"), pathsPage, paths);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Apply, this);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] { save_settings(); accept(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, &SettingsDialog::save_settings);
    connect(navigation_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* current) {
        if (!current) return;
        const int index = current->data(0, Qt::UserRole).toInt();
        if (index >= 0 && index < pages_->count()) pages_->setCurrentIndex(index);
        if (current->text(0) == tr("Advanced") || current->text(0) == tr("N64")) {
            if (auto* tabs = pages_->currentWidget()->findChild<QTabWidget*>())
                tabs->setCurrentIndex(current->text(0) == tr("Advanced") ? 1 : 0);
        }
    });

    select_page(initialPage);
}

void SettingsDialog::add_page(const QString& key, const QString&, QWidget* page, QTreeWidgetItem* item) {
    const int existing = pages_->indexOf(page);
    const int index = existing >= 0 ? existing : pages_->addWidget(page);
    if (item) {
        item->setData(0, Qt::UserRole, index);
        item->setData(0, Qt::UserRole + 1, key);
    }
}

void SettingsDialog::select_page(const QString& key) {
    for (int i = 0; i < navigation_->topLevelItemCount(); ++i) {
        auto* top = navigation_->topLevelItem(i);
        if (top->data(0, Qt::UserRole + 1).toString() == key) {
            navigation_->setCurrentItem(top);
            return;
        }
        for (int j = 0; j < top->childCount(); ++j) {
            auto* child = top->child(j);
            if (child->data(0, Qt::UserRole + 1).toString() == key) {
                navigation_->setCurrentItem(child);
                return;
            }
        }
    }
}

void SettingsDialog::save_settings() {
    QSettings settings;
    const auto combos = findChildren<QComboBox*>();
    for (auto* widget : combos)
        if (!widget->objectName().isEmpty())
            settings.setValue(QStringLiteral("settings/") + widget->objectName(), widget->currentText());
    const auto checks = findChildren<QCheckBox*>();
    for (auto* widget : checks)
        if (!widget->objectName().isEmpty())
            settings.setValue(QStringLiteral("settings/") + widget->objectName(), widget->isChecked());
    const auto spins = findChildren<QSpinBox*>();
    for (auto* widget : spins)
        if (!widget->objectName().isEmpty())
            settings.setValue(QStringLiteral("settings/") + widget->objectName(), widget->value());
    const auto sliders = findChildren<QSlider*>();
    for (auto* widget : sliders)
        if (!widget->objectName().isEmpty())
            settings.setValue(QStringLiteral("settings/") + widget->objectName(), widget->value());
    const auto lines = findChildren<QLineEdit*>();
    for (auto* widget : lines)
        if (!widget->objectName().isEmpty())
            settings.setValue(QStringLiteral("settings/") + widget->objectName(), widget->text());
    settings.sync();
}

} // namespace jumbo64::ui
