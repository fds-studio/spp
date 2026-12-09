/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#include "gui/MainWindow.hpp"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QStyleFactory>

static QIcon loadAppIcon() {
    const QStringList candidates = {
        QStringLiteral(":/assets/SPP.png"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/assets/SPP.png"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../assets/SPP.png"),
        QDir::currentPath() + QStringLiteral("/assets/SPP.png")
    };
    for (const QString &path : candidates) {
        if (QFileInfo::exists(path)) {
            QIcon icon(path);
            if (!icon.isNull()) return icon;
        }
    }
    return QIcon();
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setOrganizationName("FDS");
    app.setApplicationName("SppIDE");
    QGuiApplication::setDesktopFileName("spp_ide");
    app.setStyle(QStyleFactory::create("Fusion"));

    QIcon appIcon = loadAppIcon();
    if (!appIcon.isNull()) {
        app.setWindowIcon(appIcon);
    }

    QPalette darkPalette;
    darkPalette.setColor(QPalette::Window, QColor(37, 37, 38));
    darkPalette.setColor(QPalette::WindowText, QColor(220, 220, 220));
    darkPalette.setColor(QPalette::Base, QColor(30, 30, 30));
    darkPalette.setColor(QPalette::AlternateBase, QColor(45, 45, 48));
    darkPalette.setColor(QPalette::Text, QColor(220, 220, 220));
    darkPalette.setColor(QPalette::Button, QColor(51, 51, 55));
    darkPalette.setColor(QPalette::ButtonText, QColor(220, 220, 220));
    darkPalette.setColor(QPalette::Highlight, QColor(38, 79, 120));
    darkPalette.setColor(QPalette::HighlightedText, Qt::white);
    app.setPalette(darkPalette);

    MainWindow window;
    window.show();
    return app.exec();
}