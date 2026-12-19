#pragma once

#include <QDialog>

namespace jumbo64::ui {

class AboutDialog final : public QDialog {
    Q_OBJECT

public:
    explicit AboutDialog(QWidget* parent = nullptr);
};

} // namespace jumbo64::ui
