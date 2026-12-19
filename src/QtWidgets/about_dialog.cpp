#include "about_dialog.hpp"

#include <QDialogButtonBox>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QIcon>
#include <QPushButton>
#include <QVBoxLayout>
#include <QApplication>

#ifndef JUMBO64_VERSION
#define JUMBO64_VERSION "0.1.00"
#endif

namespace jumbo64::ui {

AboutDialog::AboutDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(tr("About Jumbo64"));
    setWindowIcon(QIcon(":/images/j64.png"));
    setModal(true);
    setFixedSize(620, 390);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 18, 24, 16);
    root->setSpacing(12);

    auto* title = new QLabel(tr("Jumbo64"), this);
    QFont title_font = title->font();
    title_font.setPointSize(34);
    title_font.setWeight(QFont::Light);
    title->setFont(title_font);
    title->setAlignment(Qt::AlignHCenter);
    root->addWidget(title);

    auto* body = new QHBoxLayout;
    body->setSpacing(30);

    auto* logo = new QLabel(this);
    const QPixmap pixmap(":/images/j64.png");
    logo->setPixmap(pixmap.scaled(210, 210, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    logo->setAlignment(Qt::AlignCenter);
    logo->setMinimumWidth(220);
    body->addWidget(logo);

    auto* details = new QVBoxLayout;
    details->setSpacing(8);

    auto* version = new QLabel(QStringLiteral("v") + QStringLiteral(JUMBO64_VERSION), this);
    QFont version_font = version->font();
    version_font.setPointSize(20);
    version->setFont(version_font);
    details->addWidget(version);

    auto* info = new QLabel(
        tr("Nintendo 64 emulator project\n\n"
           "Using Qt %1\n"
           "C++20 application and emulation core\n\n"
           "Jumbo64 is an independent, open-source Nintendo 64 emulator project.")
            .arg(QString::fromLatin1(qVersion())), this);
    info->setWordWrap(true);
    info->setTextInteractionFlags(Qt::TextSelectableByMouse);
    details->addWidget(info);

    auto* links = new QLabel(
        tr("<a href=\"https://github.com/Jonathan1884/Jumbo64\">Source code</a>"
           " &nbsp;|&nbsp; <a href=\"https://github.com/Jonathan1884/Jumbo64\">Support</a>"), this);
    links->setOpenExternalLinks(true);
    details->addWidget(links);
    details->addStretch();

    body->addLayout(details, 1);
    root->addLayout(body, 1);

    auto* copyright = new QLabel(tr("Jumbo64 is not affiliated with or endorsed by Nintendo."), this);
    copyright->setAlignment(Qt::AlignCenter);
    copyright->setStyleSheet("color: palette(mid);");
    root->addWidget(copyright);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);
    root->addWidget(buttons);
}

} // namespace jumbo64::ui
