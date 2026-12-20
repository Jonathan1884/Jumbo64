#include "settings_dialog.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QWidget>
#include <QDir>
#include <QStandardPaths>
#include <QUrl>
#include <QPixmap>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMouseEvent>
#include <QGuiApplication>
#include <QScreen>
#include <QTimer>
#include <QOperatingSystemVersion>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <vector>
#include <vector>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <Xinput.h>
#include <dxgi.h>
#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include <dinput.h>
#endif

#ifdef JUMBO64_HAS_SDL3
#include <SDL3/SDL.h>
#endif

namespace jumbo64::ui {
namespace {

QStringList graphics_adapter_names() {
    QStringList names{QStringLiteral("Auto detect")};
#ifdef Q_OS_WIN
    IDXGIFactory1* factory = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) {
        for (UINT i = 0;; ++i) {
            IDXGIAdapter1* adapter = nullptr;
            if (factory->EnumAdapters1(i, &adapter) == DXGI_ERROR_NOT_FOUND) break;
            if (!adapter) continue;
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(adapter->GetDesc1(&desc))) {
                const QString name = QString::fromWCharArray(desc.Description);
                if (!name.isEmpty() && !names.contains(name)) names.push_back(name);
            }
            adapter->Release();
        }
        factory->Release();
    }
#else
    for (auto* screen : QGuiApplication::screens())
        if (screen && !names.contains(screen->name())) names.push_back(screen->name());
#endif
    return names;
}

QString joystick_direction(double x, double y) {
    const double magnitude = std::sqrt(x * x + y * y);
    if (magnitude <= 0.85) return {};
    double degrees = std::atan2(y, x) * 180.0 / 3.14159265358979323846;
    if (degrees < 0.0) degrees += 360.0;
    const int sector = static_cast<int>(std::floor((degrees + 22.5) / 45.0)) % 8;
    static const char* directions[] = {
        "Right", "Up-Right", "Up", "Up-Left",
        "Left", "Down-Left", "Down", "Down-Right"
    };
    return QString::fromLatin1(directions[sector]);
}

QStringList xinput_devices() {
    QStringList names;
#ifdef Q_OS_WIN
    for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
        XINPUT_STATE state{};
        if (XInputGetState(i, &state) == ERROR_SUCCESS)
            names.push_back(QStringLiteral("XInput Controller %1").arg(i + 1));
    }
#endif
    return names;
}

#ifdef Q_OS_WIN
class DirectInputManager {
public:
    static DirectInputManager& instance() {
        static DirectInputManager value;
        return value;
    }
    QStringList names() const {
        QStringList result;
        for (const auto& device : devices_) result.push_back(device.name);
        return result;
    }
    QHash<QString, double> levels() {
        QHash<QString, double> result;
        for (const auto& entry : devices_) {
            if (FAILED(entry.device->Poll())) entry.device->Acquire();
            DIJOYSTATE2 state{};
            if (FAILED(entry.device->GetDeviceState(sizeof(state), &state))) continue;
            for (DWORD button = 0; button < 128; ++button)
                result[QStringLiteral("Button %1").arg(button + 1)] =
                    std::max(result.value(QStringLiteral("Button %1").arg(button + 1)),
                             (state.rgbButtons[button] & 0x80) ? 1.0 : 0.0);
            const double x = state.lX / 32767.0;
            const double y = -state.lY / 32767.0;
            result["Left Stick X+"] = std::max(result.value("Left Stick X+"), std::max(0.0, x));
            result["Left Stick X-"] = std::max(result.value("Left Stick X-"), std::max(0.0, -x));
            result["Left Stick Y-"] = std::max(result.value("Left Stick Y-"), std::max(0.0, y));
            result["Left Stick Y+"] = std::max(result.value("Left Stick Y+"), std::max(0.0, -y));
            const QString direction = joystick_direction(x, y);
            if (!direction.isEmpty()) result[QStringLiteral("Left Stick ") + direction] =
                std::max(result.value(QStringLiteral("Left Stick ") + direction), std::min(1.0, std::sqrt(x*x + y*y)));
            const double rx = state.lRx / 32767.0;
            const double ry = -state.lRy / 32767.0;
            const QString rightDirection = joystick_direction(rx, ry);
            if (!rightDirection.isEmpty()) result[QStringLiteral("Right Stick ") + rightDirection] =
                std::max(result.value(QStringLiteral("Right Stick ") + rightDirection), std::min(1.0, std::sqrt(rx*rx + ry*ry)));
            const DWORD pov = state.rgdwPOV[0];
            if (pov != 0xFFFFFFFFu) {
                const int angle = static_cast<int>(pov / 100u);
                if (angle >= 315 || angle < 45) result["D-pad Up"] = 1.0;
                if (angle >= 45 && angle < 135) result["D-pad Right"] = 1.0;
                if (angle >= 135 && angle < 225) result["D-pad Down"] = 1.0;
                if (angle >= 225 && angle < 315) result["D-pad Left"] = 1.0;
            }
            result["Left Trigger"] = std::max(result.value("Left Trigger"),
                std::max({0.0, state.rglSlider[0] / 32767.0, state.lZ / 32767.0}));
        }
        return result;
    }
    QString poll() {
        for (const auto& entry : devices_) {
            if (FAILED(entry.device->Poll())) entry.device->Acquire();
            DIJOYSTATE2 state{};
            if (FAILED(entry.device->GetDeviceState(sizeof(state), &state))) continue;
            for (DWORD button = 0; button < 128; ++button) {
                if (state.rgbButtons[button] & 0x80)
                    return QStringLiteral("Button %1").arg(button + 1);
            }
            const DWORD pov = state.rgdwPOV[0];
            if (pov != 0xFFFFFFFFu) {
                const int angle = static_cast<int>(pov / 100u);
                if (angle >= 315 || angle < 45) return QStringLiteral("D-pad Up");
                if (angle >= 45 && angle < 135) return QStringLiteral("D-pad Right");
                if (angle >= 135 && angle < 225) return QStringLiteral("D-pad Down");
                if (angle >= 225 && angle < 315) return QStringLiteral("D-pad Left");
            }
            const QString direction = joystick_direction(state.lX / 32767.0, -state.lY / 32767.0);
            if (!direction.isEmpty()) return QStringLiteral("Left Stick ") + direction;
            const QString rightDirection = joystick_direction(state.lRx / 32767.0, -state.lRy / 32767.0);
            if (!rightDirection.isEmpty()) return QStringLiteral("Right Stick ") + rightDirection;
            if (state.rglSlider[0] > 29490) return QStringLiteral("Left Trigger");
        }
        return {};
    }
private:
    struct Entry { IDirectInputDevice8W* device{}; QString name; };
    IDirectInput8W* input_{};
    std::vector<Entry> devices_;

    static BOOL CALLBACK enumerate_device(const DIDEVICEINSTANCEW* instance, VOID* context) {
        auto* self = static_cast<DirectInputManager*>(context);
        IDirectInputDevice8W* device = nullptr;
        if (FAILED(self->input_->CreateDevice(instance->guidInstance, &device, nullptr)))
            return DIENUM_CONTINUE;
        if (FAILED(device->SetDataFormat(&c_dfDIJoystick2)) ||
            FAILED(device->SetCooperativeLevel(GetDesktopWindow(), DISCL_BACKGROUND | DISCL_NONEXCLUSIVE))) {
            device->Release();
            return DIENUM_CONTINUE;
        }
        const DWORD axisOffsets[] = {DIJOFS_X, DIJOFS_Y, DIJOFS_Z, DIJOFS_RX, DIJOFS_RY, DIJOFS_RZ, DIJOFS_SLIDER(0), DIJOFS_SLIDER(1)};
        for (const DWORD offset : axisOffsets) {
            DIPROPRANGE range{};
            range.diph.dwSize = sizeof(range);
            range.diph.dwHeaderSize = sizeof(range.diph);
            range.diph.dwHow = DIPH_BYOFFSET;
            range.diph.dwObj = offset;
            range.lMin = -32768;
            range.lMax = 32767;
            device->SetProperty(DIPROP_RANGE, &range.diph);
        }
        device->Acquire();
        self->devices_.push_back({device, QString::fromWCharArray(instance->tszProductName)});
        return DIENUM_CONTINUE;
    }

    DirectInputManager() {
        if (SUCCEEDED(DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION,
                IID_IDirectInput8W, reinterpret_cast<void**>(&input_), nullptr))) {
            input_->EnumDevices(DI8DEVCLASS_GAMECTRL, enumerate_device, this, DIEDFL_ATTACHEDONLY);
        }
    }
    ~DirectInputManager() {
        for (auto& entry : devices_) {
            entry.device->Unacquire();
            entry.device->Release();
        }
        if (input_) input_->Release();
    }
};
#endif

QStringList controller_device_names() {
    QStringList names{QStringLiteral("Auto detect"), QStringLiteral("Keyboard + Mouse")};
    names.append(xinput_devices());
#ifdef Q_OS_WIN
    names.append(DirectInputManager::instance().names());
#endif
#ifdef JUMBO64_HAS_SDL3
    if (SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
        int count = 0;
        SDL_JoystickID* ids = SDL_GetGamepads(&count);
        for (int i = 0; ids && i < count; ++i) {
            SDL_Gamepad* pad = SDL_OpenGamepad(ids[i]);
            if (!pad) continue;
            const char* rawName = SDL_GetGamepadName(pad);
            const QString name = QStringLiteral("SDL: ") +
                QString::fromUtf8(rawName ? rawName : "Gamepad");
            if (!names.contains(name)) names.push_back(name);
            SDL_CloseGamepad(pad);
        }
        SDL_free(ids);
    }
#endif
    return names;
}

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

QWidget* percent_slider(const QString& key, int minimum, int maximum, int fallback,
                        const QString& description, QWidget* parent) {
    auto* holder = new QWidget(parent);
    auto* row = new QHBoxLayout(holder);
    row->setContentsMargins(0, 0, 0, 0);
    auto* control = new QSlider(Qt::Horizontal, holder);
    control->setObjectName(key);
    control->setRange(minimum, maximum);
    control->setSingleStep(1);
    control->setPageStep(10);
    control->setTickPosition(QSlider::TicksBelow);
    QSettings settings;
    control->setValue(settings.value(QStringLiteral("settings/") + key, fallback).toInt());
    auto* value = new QLabel(holder);
    value->setMinimumWidth(76);
    value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto update = [control, value, description] {
        const double factor = control->value() / 100.0;
        value->setText(QStringLiteral("%1% (%2×)").arg(control->value()).arg(factor, 0, 'f', 2));
        control->setToolTip(QStringLiteral("%1: %2% (%3×)").arg(description)
            .arg(control->value()).arg(factor, 0, 'f', 2));
    };
    QObject::connect(control, &QSlider::valueChanged, holder, [update](int) { update(); });
    update();
    row->addWidget(control, 1);
    row->addWidget(value);
    return holder;
}

QWidget* stepped_slider(const QString& key, int minimum, int maximum, int step, int fallback,
                        const QString& suffix, QWidget* parent) {
    auto* holder = new QWidget(parent);
    auto* row = new QHBoxLayout(holder);
    row->setContentsMargins(0, 0, 0, 0);
    auto* control = new QSlider(Qt::Horizontal, holder);
    control->setObjectName(key);
    control->setRange(minimum, maximum);
    control->setSingleStep(step);
    control->setPageStep(step * 2);
    QSettings settings;
    int value = settings.value(QStringLiteral("settings/") + key, fallback).toInt();
    value = std::clamp(value, minimum, maximum);
    value = minimum + ((value - minimum + step / 2) / step) * step;
    control->setValue(value);
    auto* label = new QLabel(holder);
    label->setMinimumWidth(76);
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto update = [control, label, suffix] { label->setText(QString::number(control->value()) + suffix); };
    QObject::connect(control, &QSlider::valueChanged, holder, [=](int current) {
        const int snapped = minimum + ((current - minimum + step / 2) / step) * step;
        if (snapped != current) {
            const QSignalBlocker blocker(control);
            control->setValue(std::clamp(snapped, minimum, maximum));
        }
        update();
    });
    update();
    row->addWidget(control, 1);
    row->addWidget(label);
    return holder;
}

void add_note(QVBoxLayout* layout, const QString& text) {
    auto* label = new QLabel(text);
    label->setWordWrap(true);
    label->setStyleSheet(QStringLiteral("color: palette(mid);"));
    layout->addWidget(label);
}

class MappingEditor final : public QLineEdit {
public:
    explicit MappingEditor(QWidget* parent = nullptr) : QLineEdit(parent), pollTimer_(new QTimer(this)) {
        setPlaceholderText(tr("Click to bind; right-click for expression editor"));
        setReadOnly(true);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        pollTimer_->setInterval(16);
        QObject::connect(pollTimer_, &QTimer::timeout, this, [this] { poll_gamepads(); });
    }
protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (listening_) {
            QString buttonName;
            switch (event->button()) {
            case Qt::LeftButton: buttonName = QStringLiteral("Mouse Left"); break;
            case Qt::RightButton: buttonName = QStringLiteral("Mouse Right"); break;
            case Qt::MiddleButton: buttonName = QStringLiteral("Mouse Middle"); break;
            case Qt::BackButton: buttonName = QStringLiteral("Mouse Back"); break;
            case Qt::ForwardButton: buttonName = QStringLiteral("Mouse Forward"); break;
            default: break;
            }
            if (!buttonName.isEmpty()) accept_capture(buttonName);
            event->accept();
            return;
        }
        if (event->button() == Qt::RightButton) {
            open_expression_editor();
            event->accept();
            return;
        }
        if (event->button() == Qt::LeftButton) {
            listening_ = true;
            setStyleSheet(QStringLiteral("QLineEdit { border: 2px solid #d89b25; }"));
            setText(tr("Press a key or move an axis / trigger..."));
            setFocus();
            pollTimer_->start();
            event->accept();
            return;
        }
        QLineEdit::mousePressEvent(event);
    }
    void keyPressEvent(QKeyEvent* event) override {
        if (!listening_) { QLineEdit::keyPressEvent(event); return; }
        if (event->key() == Qt::Key_Escape) {
            listening_ = false;
            pollTimer_->stop();
            setStyleSheet({});
            setText({});
            return;
        }
        const QString key = QKeySequence(event->key()).toString();
        if (!key.isEmpty()) setText(QStringLiteral("Keyboard: ") + key);
        listening_ = false;
        pollTimer_->stop();
        setStyleSheet({});
    }
private:
    bool listening_{false};
    QTimer* pollTimer_{};

    void accept_capture(const QString& value) {
        if (value.isEmpty()) return;
        setText(value);
        listening_ = false;
        pollTimer_->stop();
        setStyleSheet({});
    }

    void poll_gamepads() {
#ifdef Q_OS_WIN
        for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
            XINPUT_STATE state{};
            if (XInputGetState(i, &state) != ERROR_SUCCESS) continue;
            const auto& g = state.Gamepad;
            const WORD b = g.wButtons;
            QString value;
            const auto button = [&](WORD flag, const char* name) {
                if (b & flag) value = QString::fromLatin1(name);
            };
            button(XINPUT_GAMEPAD_A, "A"); button(XINPUT_GAMEPAD_B, "B");
            button(XINPUT_GAMEPAD_X, "X"); button(XINPUT_GAMEPAD_Y, "Y");
            button(XINPUT_GAMEPAD_START, "Start"); button(XINPUT_GAMEPAD_BACK, "Back");
            button(XINPUT_GAMEPAD_LEFT_SHOULDER, "LB"); button(XINPUT_GAMEPAD_RIGHT_SHOULDER, "RB");
            button(XINPUT_GAMEPAD_DPAD_UP, "D-pad Up"); button(XINPUT_GAMEPAD_DPAD_DOWN, "D-pad Down");
            button(XINPUT_GAMEPAD_DPAD_LEFT, "D-pad Left"); button(XINPUT_GAMEPAD_DPAD_RIGHT, "D-pad Right");
            const double lx = g.sThumbLX / 32767.0;
            const double ly = g.sThumbLY / 32767.0;
            const double rx = g.sThumbRX / 32767.0;
            const double ry = -g.sThumbRY / 32767.0;
            const QString leftDirection = joystick_direction(lx, ly);
            const QString rightDirection = joystick_direction(rx, ry);
            if (value.isEmpty() && !leftDirection.isEmpty())
                value = QStringLiteral("Left Stick ") + leftDirection;
            if (value.isEmpty() && !rightDirection.isEmpty())
                value = QStringLiteral("Right Stick ") + rightDirection;
            if (value.isEmpty() && g.bLeftTrigger / 255.0 > 0.90) value = QStringLiteral("Left Trigger");
            if (value.isEmpty() && g.bRightTrigger / 255.0 > 0.90) value = QStringLiteral("Right Trigger");
            if (!value.isEmpty()) { accept_capture(value); return; }
        }
        const QString directInputValue = DirectInputManager::instance().poll();
        if (!directInputValue.isEmpty()) { accept_capture(directInputValue); return; }
#endif
#ifdef JUMBO64_HAS_SDL3
        if (SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
            int count = 0;
            SDL_PumpEvents();
            SDL_JoystickID* ids = SDL_GetGamepads(&count);
            for (int i = 0; ids && i < count; ++i) {
                SDL_Gamepad* pad = SDL_OpenGamepad(ids[i]);
                if (!pad) continue;
                QString value;
                const auto button = [&](SDL_GamepadButton id, const char* label) {
                    if (SDL_GetGamepadButton(pad, id))
                        value = QString::fromLatin1(label);
                };
                button(SDL_GAMEPAD_BUTTON_SOUTH, "A");
                button(SDL_GAMEPAD_BUTTON_EAST, "B");
                button(SDL_GAMEPAD_BUTTON_WEST, "X");
                button(SDL_GAMEPAD_BUTTON_NORTH, "Y");
                button(SDL_GAMEPAD_BUTTON_START, "Start");
                button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "LB");
                button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "RB");
                button(SDL_GAMEPAD_BUTTON_DPAD_UP, "D-pad Up");
                button(SDL_GAMEPAD_BUTTON_DPAD_DOWN, "D-pad Down");
                button(SDL_GAMEPAD_BUTTON_DPAD_LEFT, "D-pad Left");
                button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, "D-pad Right");
                const auto axis = [&](SDL_GamepadAxis id) {
                    return SDL_GetGamepadAxis(pad, id) / 32767.0;
                };
                const double lx = axis(SDL_GAMEPAD_AXIS_LEFTX);
                const double ly = -axis(SDL_GAMEPAD_AXIS_LEFTY);
                const double rx = axis(SDL_GAMEPAD_AXIS_RIGHTX);
                const double ry = axis(SDL_GAMEPAD_AXIS_RIGHTY);
                const QString leftDirection = joystick_direction(lx, ly);
                const QString rightDirection = joystick_direction(rx, ry);
                if (value.isEmpty() && !leftDirection.isEmpty())
                    value = QStringLiteral("Left Stick ") + leftDirection;
                if (value.isEmpty() && !rightDirection.isEmpty())
                    value = QStringLiteral("Right Stick ") + rightDirection;
                if (value.isEmpty() && axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 0.90) value = QStringLiteral("Left Trigger");
                if (value.isEmpty() && axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 0.90) value = QStringLiteral("Right Trigger");
                SDL_CloseGamepad(pad);
                if (!value.isEmpty()) {
                    SDL_free(ids);
                    accept_capture(value);
                    return;
                }
            }
            SDL_free(ids);
        }
#endif
    }
    void open_expression_editor() {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Input expression"));
        dialog.resize(560, 440);
        auto* root = new QVBoxLayout(&dialog);
        auto* source = new QComboBox(&dialog);
        source->addItems({tr("All devices"), tr("Keyboard"), tr("Mouse"), tr("Gamepad 1"),
                          tr("Gamepad 2"), tr("Gamepad 3"), tr("Gamepad 4")});
        root->addWidget(source);
        auto* list = new QTreeWidget(&dialog);
        list->setColumnCount(2);
        list->setHeaderLabels({tr("Available input"), tr("Live value")});
        list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        list->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        QStringList choices{
            "A", "B", "X", "Y", "Start", "Z", "L", "R",
            "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right",
            "Left Stick X-", "Left Stick X+", "Left Stick Y-", "Left Stick Y+",
            "Right Stick X-", "Right Stick X+", "Right Stick Y-", "Right Stick Y+",
            "Left Trigger", "Right Trigger",
            "Mouse Left", "Mouse Right", "Mouse Middle", "Mouse Back", "Mouse Forward"
        };
        for (const QString& direction : {QStringLiteral("Right"), QStringLiteral("Up-Right"),
                 QStringLiteral("Up"), QStringLiteral("Up-Left"), QStringLiteral("Left"),
                 QStringLiteral("Down-Left"), QStringLiteral("Down"), QStringLiteral("Down-Right")}) {
            choices.push_back(QStringLiteral("Left Stick ") + direction);
            choices.push_back(QStringLiteral("Right Stick ") + direction);
        }
        for (int button = 1; button <= 128; ++button)
            choices.push_back(QStringLiteral("Button %1").arg(button));
        for (int key = Qt::Key_A; key <= Qt::Key_Z; ++key)
            choices.push_back(QStringLiteral("Keyboard: %1").arg(QKeySequence(key).toString()));
        for (int key = Qt::Key_0; key <= Qt::Key_9; ++key)
            choices.push_back(QStringLiteral("Keyboard: %1").arg(QKeySequence(key).toString()));
        for (int key = Qt::Key_F1; key <= Qt::Key_F24; ++key)
            choices.push_back(QStringLiteral("Keyboard: %1").arg(QKeySequence(key).toString()));
        for (const int key : {Qt::Key_Space, Qt::Key_Return, Qt::Key_Enter, Qt::Key_Escape,
                 Qt::Key_Tab, Qt::Key_Backspace, Qt::Key_Insert, Qt::Key_Delete,
                 Qt::Key_Home, Qt::Key_End, Qt::Key_PageUp, Qt::Key_PageDown,
                 Qt::Key_Up, Qt::Key_Down, Qt::Key_Left, Qt::Key_Right,
                 Qt::Key_Shift, Qt::Key_Control, Qt::Key_Alt}) {
            choices.push_back(QStringLiteral("Keyboard: %1").arg(QKeySequence(key).toString()));
        }
        for (const auto& choice : choices) {
            auto* item = new QTreeWidgetItem(list, {choice, QString()});
            const QString kind = choice.startsWith(QStringLiteral("Keyboard:")) ? QStringLiteral("keyboard") :
                                 choice.startsWith(QStringLiteral("Mouse")) ? QStringLiteral("mouse") :
                                 QStringLiteral("gamepad");
            item->setData(0, Qt::UserRole, kind);
            auto* level = new QProgressBar(list);
            level->setRange(0, 100);
            level->setValue(0);
            level->setFormat(QStringLiteral("0.00"));
            level->setMaximumWidth(120);
            list->setItemWidget(item, 1, level);
        }
        const auto filter_inputs = [=](const QString& selected) {
            if (selected == tr("All devices")) {
                for (int i = 0; i < list->topLevelItemCount(); ++i)
                    list->topLevelItem(i)->setHidden(false);
                return;
            }
            const QString kind = selected == tr("Keyboard") ? QStringLiteral("keyboard") :
                                 selected == tr("Mouse") ? QStringLiteral("mouse") :
                                 QStringLiteral("gamepad");
            for (int i = 0; i < list->topLevelItemCount(); ++i) {
                auto* item = list->topLevelItem(i);
                item->setHidden(item->data(0, Qt::UserRole).toString() != kind);
            }
        };
        QObject::connect(source, &QComboBox::currentTextChanged, &dialog, filter_inputs);
        filter_inputs(source->currentText());
        root->addWidget(list, 1);
        auto* levelTimer = new QTimer(&dialog);
        levelTimer->setInterval(16);
        QObject::connect(levelTimer, &QTimer::timeout, &dialog, [=] {
            QHash<QString, double> levels;
            const Qt::MouseButtons mouseButtons = QGuiApplication::mouseButtons();
            levels["Mouse Left"] = (mouseButtons & Qt::LeftButton) ? 1.0 : 0.0;
            levels["Mouse Right"] = (mouseButtons & Qt::RightButton) ? 1.0 : 0.0;
            levels["Mouse Middle"] = (mouseButtons & Qt::MiddleButton) ? 1.0 : 0.0;
            levels["Mouse Back"] = (mouseButtons & Qt::BackButton) ? 1.0 : 0.0;
            levels["Mouse Forward"] = (mouseButtons & Qt::ForwardButton) ? 1.0 : 0.0;
#ifdef Q_OS_WIN
            for (DWORD padIndex = 0; padIndex < XUSER_MAX_COUNT; ++padIndex) {
                XINPUT_STATE state{};
                if (XInputGetState(padIndex, &state) != ERROR_SUCCESS) continue;
                const auto& gamepad = state.Gamepad;
                const WORD buttons = gamepad.wButtons;
                const auto setDigital = [&](const QString& name, WORD mask) {
                    if (buttons & mask) levels[name] = 1.0;
                };
                setDigital("A", XINPUT_GAMEPAD_A); setDigital("B", XINPUT_GAMEPAD_B);
                setDigital("X", XINPUT_GAMEPAD_X); setDigital("Y", XINPUT_GAMEPAD_Y);
                setDigital("Start", XINPUT_GAMEPAD_START); setDigital("Z", XINPUT_GAMEPAD_BACK);
                setDigital("L", XINPUT_GAMEPAD_LEFT_SHOULDER);
                setDigital("R", XINPUT_GAMEPAD_RIGHT_SHOULDER);
                setDigital("D-pad Up", XINPUT_GAMEPAD_DPAD_UP);
                setDigital("D-pad Down", XINPUT_GAMEPAD_DPAD_DOWN);
                setDigital("D-pad Left", XINPUT_GAMEPAD_DPAD_LEFT);
                setDigital("D-pad Right", XINPUT_GAMEPAD_DPAD_RIGHT);
                const double lx = gamepad.sThumbLX / 32767.0;
                const double ly = gamepad.sThumbLY / 32767.0;
                const double rx = gamepad.sThumbRX / 32767.0;
                const double ry = gamepad.sThumbRY / 32767.0;
                levels["Left Stick X+"] = std::max(levels.value("Left Stick X+"), std::max(0.0, lx));
                levels["Left Stick X-"] = std::max(levels.value("Left Stick X-"), std::max(0.0, -lx));
                levels["Left Stick Y-"] = std::max(levels.value("Left Stick Y-"), std::max(0.0, ly));
                levels["Left Stick Y+"] = std::max(levels.value("Left Stick Y+"), std::max(0.0, -ly));
                const QString leftDirection = joystick_direction(lx, ly);
                if (!leftDirection.isEmpty()) levels[QStringLiteral("Left Stick ") + leftDirection] =
                    std::max(levels.value(QStringLiteral("Left Stick ") + leftDirection), std::min(1.0, std::sqrt(lx*lx + ly*ly)));
                levels["Right Stick X+"] = std::max(levels.value("Right Stick X+"), std::max(0.0, rx));
                levels["Right Stick X-"] = std::max(levels.value("Right Stick X-"), std::max(0.0, -rx));
                levels["Right Stick Y-"] = std::max(levels.value("Right Stick Y-"), std::max(0.0, ry));
                levels["Right Stick Y+"] = std::max(levels.value("Right Stick Y+"), std::max(0.0, -ry));
                const QString rightDirection = joystick_direction(rx, ry);
                if (!rightDirection.isEmpty()) levels[QStringLiteral("Right Stick ") + rightDirection] =
                    std::max(levels.value(QStringLiteral("Right Stick ") + rightDirection), std::min(1.0, std::sqrt(rx*rx + ry*ry)));
                levels["Left Trigger"] = std::max(levels.value("Left Trigger"), gamepad.bLeftTrigger / 255.0);
                levels["Right Trigger"] = std::max(levels.value("Right Trigger"), gamepad.bRightTrigger / 255.0);
            }
#endif
#ifdef Q_OS_WIN
            const auto directInputLevels = DirectInputManager::instance().levels();
            for (auto it = directInputLevels.cbegin(); it != directInputLevels.cend(); ++it)
                levels[it.key()] = std::max(levels.value(it.key()), it.value());
#endif
#ifdef JUMBO64_HAS_SDL3
            if (SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
                SDL_PumpEvents();
                int padCount = 0;
                SDL_JoystickID* padIds = SDL_GetGamepads(&padCount);
                for (int padIndex = 0; padIds && padIndex < padCount; ++padIndex) {
                    SDL_Gamepad* pad = SDL_OpenGamepad(padIds[padIndex]);
                    if (!pad) continue;
                    const auto setButton = [&](const QString& name, SDL_GamepadButton button) {
                        if (SDL_GetGamepadButton(pad, button)) levels[name] = 1.0;
                    };
                    setButton("A", SDL_GAMEPAD_BUTTON_SOUTH);
                    setButton("B", SDL_GAMEPAD_BUTTON_EAST);
                    setButton("X", SDL_GAMEPAD_BUTTON_WEST);
                    setButton("Y", SDL_GAMEPAD_BUTTON_NORTH);
                    setButton("Start", SDL_GAMEPAD_BUTTON_START);
                    setButton("Z", SDL_GAMEPAD_BUTTON_BACK);
                    setButton("L", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
                    setButton("R", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
                    setButton("D-pad Up", SDL_GAMEPAD_BUTTON_DPAD_UP);
                    setButton("D-pad Down", SDL_GAMEPAD_BUTTON_DPAD_DOWN);
                    setButton("D-pad Left", SDL_GAMEPAD_BUTTON_DPAD_LEFT);
                    setButton("D-pad Right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
                    const auto axis = [&](SDL_GamepadAxis id) { return SDL_GetGamepadAxis(pad, id) / 32767.0; };
                    const double lx = axis(SDL_GAMEPAD_AXIS_LEFTX);
                    const double ly = -axis(SDL_GAMEPAD_AXIS_LEFTY);
                    const double rx = axis(SDL_GAMEPAD_AXIS_RIGHTX);
                    const double ry = -axis(SDL_GAMEPAD_AXIS_RIGHTY);
                    levels["Left Stick X+"] = std::max(levels.value("Left Stick X+"), std::max(0.0, lx));
                    levels["Left Stick X-"] = std::max(levels.value("Left Stick X-"), std::max(0.0, -lx));
                    levels["Left Stick Y-"] = std::max(levels.value("Left Stick Y-"), std::max(0.0, ly));
                    levels["Left Stick Y+"] = std::max(levels.value("Left Stick Y+"), std::max(0.0, -ly));
                    const QString leftDirection = joystick_direction(lx, ly);
                    if (!leftDirection.isEmpty()) levels[QStringLiteral("Left Stick ") + leftDirection] =
                        std::max(levels.value(QStringLiteral("Left Stick ") + leftDirection), std::min(1.0, std::sqrt(lx*lx + ly*ly)));
                    levels["Right Stick X+"] = std::max(levels.value("Right Stick X+"), std::max(0.0, rx));
                    levels["Right Stick X-"] = std::max(levels.value("Right Stick X-"), std::max(0.0, -rx));
                    levels["Right Stick Y-"] = std::max(levels.value("Right Stick Y-"), std::max(0.0, ry));
                    levels["Right Stick Y+"] = std::max(levels.value("Right Stick Y+"), std::max(0.0, -ry));
                    const QString rightDirection = joystick_direction(rx, ry);
                    if (!rightDirection.isEmpty()) levels[QStringLiteral("Right Stick ") + rightDirection] =
                        std::max(levels.value(QStringLiteral("Right Stick ") + rightDirection), std::min(1.0, std::sqrt(rx*rx + ry*ry)));
                    levels["Left Trigger"] = std::max(levels.value("Left Trigger"), axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
                    levels["Right Trigger"] = std::max(levels.value("Right Trigger"), axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
                    SDL_CloseGamepad(pad);
                }
                SDL_free(padIds);
            }
#endif
            for (int row = 0; row < list->topLevelItemCount(); ++row) {
                auto* item = list->topLevelItem(row);
                auto* bar = qobject_cast<QProgressBar*>(list->itemWidget(item, 1));
                if (!bar) continue;
                const double level = std::clamp(levels.value(item->text(0), 0.0), 0.0, 1.0);
                bar->setValue(static_cast<int>(std::lround(level * 100.0)));
                bar->setFormat(QString::number(level, 'f', 2));
            }
        });
        levelTimer->start();
        auto* expression = new QLineEdit(text(), &dialog);
        expression->setPlaceholderText(tr("A OR B AND ..."));
        root->addWidget(expression);
        auto* row = new QHBoxLayout;
        auto* insertInput = new QPushButton(tr("Insert input"), &dialog);
        auto* operators = new QComboBox(&dialog);
        operators->addItems({"AND", "OR", "NOR", "XOR", "NAND"});
        auto* insertOperator = new QPushButton(tr("Insert operator"), &dialog);
        row->addWidget(insertInput);
        row->addWidget(operators);
        row->addWidget(insertOperator);
        root->addLayout(row);
        QObject::connect(insertInput, &QPushButton::clicked, &dialog, [=] {
            if (!list->currentItem()) return;
            if (!expression->text().isEmpty()) expression->insert(QStringLiteral(" "));
            expression->insert(list->currentItem()->text(0));
        });
        QObject::connect(insertOperator, &QPushButton::clicked, &dialog, [=] {
            if (!expression->text().isEmpty()) expression->insert(QStringLiteral(" "));
            expression->insert(operators->currentText() + QStringLiteral(" "));
        });
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        root->addWidget(buttons);
        QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() == QDialog::Accepted) setText(expression->text());
    }
};

QWidget* mapping_block(int port, const QString& title, const QStringList& controls, QWidget* parent) {
    auto* group = new QGroupBox(title, parent);
    auto* form = new QFormLayout(group);
    for (const auto& name : controls) {
        auto* editor = new MappingEditor(group);
        editor->setObjectName(QStringLiteral("controller/%1/%2").arg(port).arg(name));
        QSettings settings;
        editor->setText(settings.value(QStringLiteral("settings/") + editor->objectName()).toString());
        form->addRow(name, editor);
    }
    return group;
}

QWidget* controller_page(int port, QWidget* parent = nullptr) {
    auto* page = new QWidget(parent);
    auto* root = new QVBoxLayout(page);
    auto* enabled = check(QStringLiteral("controller/%1/enabled").arg(port),
                          QObject::tr("Enable Controller %1").arg(port), port == 1, page);
    root->addWidget(enabled);
    auto* deviceRow = new QFormLayout;
    auto* device = combo(QStringLiteral("controller/%1/device").arg(port),
        controller_device_names(), "Auto detect", page);
    deviceRow->addRow(QObject::tr("Device"), device);
    root->addLayout(deviceRow);

    auto* diagramRow = new QHBoxLayout;
    auto* left = new QVBoxLayout;
    left->addWidget(mapping_block(port, QObject::tr("Digital pad"), {"D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right"}, page));
    left->addWidget(mapping_block(port, QObject::tr("Left analog stick"), {"Stick Y− (Up)", "Stick Y+ (Down)", "Stick X− (Left)", "Stick X+ (Right)"}, page));
    auto* art = new QLabel(page);
    art->setPixmap(QPixmap(QStringLiteral(":/images/controller.png")).scaled(300, 190, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    art->setAlignment(Qt::AlignCenter);
    art->setMinimumWidth(230);
    auto* right = new QVBoxLayout;
    right->addWidget(mapping_block(port, QObject::tr("Face buttons"), {"A", "B", "C-Up", "C-Down", "C-Left", "C-Right"}, page));
    right->addWidget(mapping_block(port, QObject::tr("Shoulders and triggers"), {"Z trigger", "L shoulder", "R shoulder"}, page));
    diagramRow->addLayout(left, 1);
    diagramRow->addWidget(art, 0, Qt::AlignCenter);
    diagramRow->addLayout(right, 1);
    root->addLayout(diagramRow, 1);
    add_note(root, QObject::tr("Every N64 control can be bound to any keyboard key, mouse button, gamepad button, D-pad direction, stick direction, or analog trigger. Use the expression editor for combinations (AND / OR / XOR / NOR / NAND). Stick directions are available as axis components and eight-way directions."));
    return page;
}

} // namespace

SettingsDialog::SettingsDialog(const QString& initialPage, QWidget* parent) : QDialog(parent) {
    setWindowTitle(tr("Jumbo64 Settings"));
    resize(980, 700);
    setMinimumSize(800, 560);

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
    auto* graphics = new QTreeWidgetItem(navigation_, {tr("Graphics")});
    auto* controllers = new QTreeWidgetItem(navigation_, {tr("Controllers")});
    auto* interfaceItem = new QTreeWidgetItem(navigation_, {tr("Interface")});
    auto* audio = new QTreeWidgetItem(navigation_, {tr("Audio")});
    auto* paths = new QTreeWidgetItem(navigation_, {tr("Paths")});
    navigation_->expandAll();

    QVBoxLayout* layout = nullptr;
    auto* mainPage = page_with_layout(layout);
    auto* mainForm = new QFormLayout;
    mainForm->addRow(tr("Console language"), combo("main/language",
        {"System", "English", "French", "German", "Spanish", "Japanese", "Chinese"}, "System", mainPage));
    mainForm->addRow(tr("Confirm actions"), combo("main/confirm",
        {"Always", "On destructive actions", "Never"}, "On destructive actions", mainPage));
    layout->addLayout(mainForm);
    layout->addWidget(check("main/auto_update", tr("Check for updates at startup"), true, mainPage));
    layout->addWidget(check("main/confirm_exit", tr("Confirm before exiting while a game is running"), true, mainPage));
    layout->addStretch();
    add_page("Main", tr("Main"), mainPage, main);

    auto* emulationPage = page_with_layout(layout);
    auto* emulationTabs = new QTabWidget(emulationPage);
    auto* n64Page = new QWidget(emulationTabs);
    auto* n64Form = new QFormLayout(n64Page);
    n64Form->addRow(tr("Forced accessory"), combo("n64/forced_addon",
        {"Auto / Game default", "None", "64DD", "Wide-Boy 64 AGB", "Wide-Boy 64 CGB"}, "Auto / Game default", n64Page));
    n64Form->addRow(tr("Forced region"), combo("n64/region", {"Auto", "NTSC", "PAL", "MPAL"}, "Auto", n64Page));
    n64Form->addRow(tr("Forced frame rate"), combo("n64/fps", {"Auto", "50 Hz", "59.94 Hz", "60 Hz"}, "Auto", n64Page));
    emulationTabs->addTab(n64Page, tr("N64"));
    auto* advancedPage = new QWidget(emulationTabs);
    auto* advancedForm = new QFormLayout(advancedPage);
    advancedForm->addRow(tr("Native RDRAM size"), percent_slider("memory/native_scale", 10, 500, 100, tr("Native RDRAM"), advancedPage));
    advancedForm->addRow(tr("64DD expansion RAM size"), percent_slider("memory/dd_scale", 10, 500, 100, tr("64DD RAM"), advancedPage));
    advancedForm->addRow(tr("64DD VRAM size"), percent_slider("memory/dd_vram_scale", 10, 500, 100, tr("64DD VRAM"), advancedPage));
    advancedForm->addRow(tr("SP DMEM / IMEM size"), percent_slider("memory/sp_scale", 10, 500, 100, tr("SP memory"), advancedPage));
    advancedForm->addRow(tr("VBI frequency"), percent_slider("timing/vbi_percent", 1, 500, 100, tr("VBI frequency"), advancedPage));
    emulationTabs->addTab(advancedPage, tr("Advanced"));
    layout->addWidget(emulationTabs);
    add_note(layout, tr("100% is the standard hardware value. Memory scaling and VBI changes are stored as preferences; the core does not yet resize hardware memory or alter its video interrupt clock."));
    auto* cpuPage = new QWidget(emulationTabs);
    auto* cpuPageLayout = new QVBoxLayout(cpuPage);
    auto* cpuTabs = new QTabWidget(cpuPage);
    auto* cpuGeneral = new QWidget(cpuTabs);
    auto* cpuForm = new QFormLayout(cpuGeneral);
    cpuForm->addRow(tr("CPU engine"), combo("cpu/engine_mode",
        {"Interpreter", "Cached Interpreter", "JIT Recompiler"}, "JIT Recompiler", cpuGeneral));
    cpuForm->addRow(tr("JIT code cache"), stepped_slider("cpu/jit_cache_mib", 8, 72, 2, 48, tr(" MiB"), cpuGeneral));
    cpuForm->addRow(tr("CPU clock multiplier"), percent_slider("cpu/clock_percent", 5, 400, 100, tr("CPU clock"), cpuGeneral));
    cpuForm->addRow(tr("I-cache size"), percent_slider("cpu/icache_scale", 10, 500, 100, tr("I-cache size"), cpuGeneral));
    cpuForm->addRow(tr("D-cache size"), percent_slider("cpu/dcache_scale", 10, 500, 100, tr("D-cache size"), cpuGeneral));
    cpuTabs->addTab(cpuGeneral, tr("General"));
    auto* cpuAdvanced = new QWidget(cpuTabs);
    auto* cpuAdvancedLayout = new QVBoxLayout(cpuAdvanced);
    cpuAdvancedLayout->addWidget(check("cpu/fast_boot", tr("Skip boot animation / use HLE boot when available"), false, cpuAdvanced));
    cpuAdvancedLayout->addWidget(check("cpu/idle_skip", tr("Idle-loop detection"), true, cpuAdvanced));
    cpuAdvancedLayout->addWidget(check("cpu/delay_slot_opt", tr("Optimize branch-delay handling"), false, cpuAdvanced));
    cpuAdvancedLayout->addWidget(check("cpu/unsafe", tr("Allow experimental performance shortcuts"), false, cpuAdvanced));
    add_note(cpuAdvancedLayout, tr("The interpreter is currently the only implemented execution engine. Cached Interpreter and JIT Recompiler are selectable targets; native code generation is not implemented yet."));
    cpuAdvancedLayout->addStretch();
    cpuTabs->addTab(cpuAdvanced, tr("Advanced"));
    cpuPageLayout->addWidget(cpuTabs);
    emulationTabs->addTab(cpuPage, tr("CPU"));
    layout->addStretch();
    add_page("Emulation", tr("Emulation"), emulationPage, emulation);


    auto* graphicsPage = page_with_layout(layout);
    auto* graphicsTabs = new QTabWidget(graphicsPage);
    auto* graphicsGeneral = new QWidget(graphicsTabs);
    auto* graphicsForm = new QFormLayout(graphicsGeneral);
    graphicsForm->addRow(tr("Internal resolution"), combo("graphics/resolution",
        {"0.25× Native", "0.5× Native", "0.75× Native", "1× Native", "2× Native", "3× Native",
         "4× Native", "5× Native", "6× Native", "7× Native", "8× Native"}, "1× Native", graphicsGeneral));
    graphicsForm->addRow(tr("Frontend renderer"), combo("graphics/renderer",
        {"Auto", "Null", "OpenGL", "GLSL", "Vulkan", "Direct3D 11", "Metal"}, "Auto", graphicsGeneral));
    auto* adapters = combo("graphics/adapter", graphics_adapter_names(), "Auto detect", graphicsGeneral);
    graphicsForm->addRow(tr("Graphics adapter"), adapters);
    graphicsForm->addRow(tr("Aspect ratio"), combo("graphics/aspect",
        {"Auto / Game default", "4:3", "16:9", "16:10", "21:9", "Stretch"}, "Auto / Game default", graphicsGeneral));
    graphicsGeneral->layout()->addWidget(check("graphics/vsync", tr("Vertical synchronization (VSync)"), true, graphicsGeneral));
    graphicsGeneral->layout()->addWidget(check("graphics/fullscreen", tr("Start in fullscreen"), false, graphicsGeneral));
    auto* adapterNote = new QLabel(tr("Adapter enumeration will populate this list when a graphics backend is initialized. The current RDP has basic fill commands but no VI scanout or renderer backend."), graphicsGeneral);
    adapterNote->setWordWrap(true);
    graphicsForm->addRow(adapterNote);
    graphicsTabs->addTab(graphicsGeneral, tr("General"));

    auto* postPage = new QWidget(graphicsTabs);
    auto* postLayout = new QHBoxLayout(postPage);
    auto* effects = new QListWidget(postPage);
    effects->setObjectName(QStringLiteral("graphics/post_effects"));
    effects->setMinimumWidth(210);
    QSettings postSettings;
    const QString savedEffect = postSettings.value(QStringLiteral("settings/graphics/post_effects"), QStringLiteral("RGB → BRG")).toString();
    effects->addItems({"RGB → BRG", "RGB → BGR", "Sepia", "Grayscale", "Invert", "HDR", "Bloom",
                       "Scanlines", "CRT curvature", "Color temperature", "Posterize", "Color levels",
                       "Channel isolation: Red", "Channel isolation: Green", "Channel isolation: Blue",
                       "Hue shift", "Saturation", "Contrast", "Brightness", "Sharpen", "Soft blur",
                       "Dither", "Night vision"});
    auto* preview = new QLabel(postPage);
    preview->setAlignment(Qt::AlignCenter);
    preview->setMinimumSize(300, 220);
    preview->setPixmap(QPixmap(QStringLiteral(":/images/postprocessing.png")).scaled(
        520, 380, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    auto* previewColumn = new QVBoxLayout;
    previewColumn->addWidget(preview, 1);
    previewColumn->addWidget(check("graphics/post_enabled", tr("Enable selected post-processing effect"), false, postPage));
    auto* strength = percent_slider("graphics/post_strength", 0, 200, 100, tr("Effect strength"), postPage);
    previewColumn->addWidget(new QLabel(tr("Effect strength")));
    previewColumn->addWidget(strength);
    const auto matches = effects->findItems(savedEffect, Qt::MatchExactly);
    if (!matches.isEmpty()) effects->setCurrentItem(matches.first());
    else effects->setCurrentRow(0);
    postLayout->addLayout(previewColumn, 1);
    postLayout->addWidget(effects);
    graphicsTabs->addTab(postPage, tr("Post-processing"));
    add_note(layout, tr("Post-processing choices are stored, but shader execution is not connected to a renderer yet."));
    layout->addWidget(graphicsTabs, 1);
    add_page("Graphics", tr("Graphics"), graphicsPage, graphics);

    auto* controllerPage = page_with_layout(layout);
    auto* controllerTabs = new QTabWidget(controllerPage);
    auto* controllerMain = new QWidget(controllerTabs);
    auto* controllerMainLayout = new QVBoxLayout(controllerMain);
    auto* controllerForm = new QFormLayout;
    controllerForm->addRow(tr("Primary input API"), combo("input/api",
        {"Standard Keyboard + Mouse", "XInput", "DirectInput", "SDL"}, "Standard Keyboard + Mouse", controllerMain));
    controllerForm->addRow(tr("Controller extension"), combo("input/extension",
        {"None", "Rumble Pak", "Controller Pak", "Transfer Pak", "Memory Pak"}, "None", controllerMain));
    controllerMainLayout->addLayout(controllerForm);
    controllerMainLayout->addWidget(check("input/keyboard_misc",
        tr("Allow keyboard/mouse as secondary miscellaneous input"), true, controllerMain));
    add_note(controllerMainLayout, tr("Only Player 1 is enabled by default. Device discovery and live polling are still being integrated; selecting an API does not imply its backend is active yet."));
    controllerMainLayout->addStretch();
    controllerTabs->addTab(controllerMain, tr("Main"));
    for (int port = 1; port <= 4; ++port)
        controllerTabs->addTab(controller_page(port, controllerTabs), tr("Controller %1").arg(port));
    layout->addWidget(controllerTabs, 1);
    add_page("Controllers", tr("Controllers"), controllerPage, controllers);

    auto* interfacePage = page_with_layout(layout);
    auto* interfaceForm = new QFormLayout;
    interfaceForm->addRow(tr("Theme"), combo("interfaceItem/theme", {"System", "Dark", "Light", "Classic"}, "System", interfacePage));
    interfaceForm->addRow(tr("Button style"), combo("interfaceItem/style", {"System", "Modern", "Flat", "Classic"}, "System", interfacePage));
    interfaceForm->addRow(tr("Language"), combo("interfaceItem/language",
        {"System", "English", "French", "German", "Spanish", "Japanese", "Chinese"}, "System", interfacePage));
    layout->addLayout(interfaceForm);
    layout->addStretch();
    add_page("Interface", tr("Interface"), interfacePage, interfaceItem);

    auto* audioPage = page_with_layout(layout);
    auto* audioForm = new QFormLayout;
    audioForm->addRow(tr("Audio API"), combo("audio/api",
        {"Auto", "Cubeb", "OpenAL", "SDL", "Null"}, "Auto", audioPage));
    audioForm->addRow(tr("Frontend sample rate"), combo("audio/frontend_rate",
        {"22050 Hz", "44100 Hz", "48000 Hz", "96000 Hz"}, "44100 Hz", audioPage));
    audioForm->addRow(tr("Emulated N64 audio rate"), combo("audio/backend_rate",
        {"Default", "22050 Hz", "44100 Hz", "48000 Hz"}, "Default", audioPage));
    layout->addLayout(audioForm);
    add_note(layout, tr("Audio API selection is a preference only until the output backends are integrated."));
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
    auto* directoryList = new QListWidget(pathsPage);
    directoryList->addItems(gameDirs->text().split(';', Qt::SkipEmptyParts));
    layout->addWidget(directoryList, 1);
    auto* pathButtons = new QHBoxLayout;
    auto* browse = new QPushButton(tr("Add directory..."), pathsPage);
    auto* remove = new QPushButton(tr("Remove directory"), pathsPage);
    pathButtons->addWidget(browse);
    pathButtons->addWidget(remove);
    pathButtons->addStretch();
    layout->addLayout(pathButtons);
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
    const bool emulationChild = key == QStringLiteral("N64") ||
                                key == QStringLiteral("Advanced") ||
                                key == QStringLiteral("CPU");
    const QString target = emulationChild ? QStringLiteral("Emulation") : key;
    for (int i = 0; i < navigation_->topLevelItemCount(); ++i) {
        auto* top = navigation_->topLevelItem(i);
        if (top->text(0) == target) {
            navigation_->setCurrentItem(top);
            if (emulationChild) {
                const int pageIndex = top->data(0, Qt::UserRole).toInt();
                if (pageIndex >= 0 && pageIndex < pages_->count()) {
                    if (auto* tabs = pages_->widget(pageIndex)->findChild<QTabWidget*>()) {
                        const int tab = key == QStringLiteral("Advanced") ? 1 :
                                        key == QStringLiteral("CPU") ? 2 : 0;
                        tabs->setCurrentIndex(tab);
                    }
                }
            }
            return;
        }
    }
}

void SettingsDialog::save_settings() {
    QSettings settings;
    for (auto* widget : findChildren<QComboBox*>())
        if (!widget->objectName().isEmpty())
            settings.setValue(QStringLiteral("settings/") + widget->objectName(), widget->currentText());
    for (auto* widget : findChildren<QCheckBox*>())
        if (!widget->objectName().isEmpty())
            settings.setValue(QStringLiteral("settings/") + widget->objectName(), widget->isChecked());
    for (auto* widget : findChildren<QSlider*>())
        if (!widget->objectName().isEmpty())
            settings.setValue(QStringLiteral("settings/") + widget->objectName(), widget->value());
    for (auto* widget : findChildren<QLineEdit*>())
        if (!widget->objectName().isEmpty())
            settings.setValue(QStringLiteral("settings/") + widget->objectName(), widget->text());
    for (auto* widget : findChildren<QListWidget*>())
        if (!widget->objectName().isEmpty() && widget->currentItem())
            settings.setValue(QStringLiteral("settings/") + widget->objectName(), widget->currentItem()->text());
    settings.sync();
}

} // namespace jumbo64::ui
