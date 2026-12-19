#include "main_window.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QIcon>

#ifndef JUMBO64_VERSION
#define JUMBO64_VERSION "0.1.00"
#endif

int main(int argc, char* argv[]) {
    QApplication application(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("Jumbo64"));
    QCoreApplication::setApplicationVersion(QStringLiteral(JUMBO64_VERSION));
    QCoreApplication::setOrganizationName(QStringLiteral("Jumbo64"));
    application.setWindowIcon(QIcon(QStringLiteral(":/images/j64.png")));

    QCommandLineParser parser;
    parser.setApplicationDescription(QObject::tr("Jumbo64 Nintendo 64 emulator"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.process(application);

    jumbo64::ui::MainWindow window;
    window.show();
    return application.exec();
}
