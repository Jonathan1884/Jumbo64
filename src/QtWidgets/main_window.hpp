#pragma once

#include <QMainWindow>
#include <QString>

class QAction;
class QTableWidget;

namespace jumbo64::ui {

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

private:
    QTableWidget* game_table_{};
    QAction* play_action_{};
    QAction* close_action_{};
    QAction* fullscreen_action_{};
    QAction* screenshot_action_{};
    QString game_directory_;

    void build_menu_bar();
    void build_tool_bar();
    void refresh_game_list();
    void choose_game_directory();
    void open_game_file();
    void play_selected_game();
    void show_settings_dialog(const QString& title);
    void show_credits();

    [[nodiscard]] QString selected_game_path() const;
};

} // namespace jumbo64::ui
