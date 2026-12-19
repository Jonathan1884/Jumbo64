#pragma once

#include <QDialog>
#include <QString>

class QTreeWidget;
class QStackedWidget;
class QTreeWidgetItem;

namespace jumbo64::ui {

class SettingsDialog final : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(const QString& initialPage = QStringLiteral("Main"),
                            QWidget* parent = nullptr);

private:
    QTreeWidget* navigation_{};
    QStackedWidget* pages_{};
    void add_page(const QString& key, const QString& title, QWidget* page,
                  QTreeWidgetItem* parent = nullptr);
    void select_page(const QString& key);
    void save_settings();
};

} // namespace jumbo64::ui
