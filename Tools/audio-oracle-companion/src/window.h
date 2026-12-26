#pragma once

#include "startup.h"
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QVBoxLayout>
#include <functional>

class ControlWindow : public QWidget {
    const Startup startup;
    const std::function<bool()> trayAvailable;
    QMenu menu;
    QSystemTrayIcon tray{QApplication::windowIcon(), this};
    QLabel *status = new QLabel(this);
    QPushButton *signIn = new QPushButton("Resume sign-in", this);
    QPushButton *refresh = new QPushButton("Refresh now", this);

    void addPreference(QVBoxLayout *layout, const QString &text, bool checked,
                       QString (Startup::*save)(bool) const) {
        auto box = new QCheckBox(text, this);
        box->setChecked(checked);
        layout->addWidget(box);
        connect(box, &QCheckBox::clicked, this, [this, box, save](bool enabled) {
            const auto error = (startup.*save)(enabled);
            if (!error.isEmpty()) {
                box->setChecked(!enabled);
                QMessageBox::warning(this, "Could not save preference", error);
            }
        });
    }

    void openWindow() {
        if (isMinimized()) showNormal();
        else show();
        raise();
        activateWindow();
    }

    void closeEvent(QCloseEvent *event) override {
        // Accept the close so an explicit Exit or desktop logout can also finish.
        event->accept();
        if (!trayAvailable()) QTimer::singleShot(0, qApp, &QApplication::quit);
    }

public:
    ControlWindow(const QString &config, const QString &file,
                  std::function<bool()> available = QSystemTrayIcon::isSystemTrayAvailable)
        : startup(config), trayAvailable(std::move(available))
    {
        setWindowTitle(QApplication::applicationDisplayName());
        setMinimumWidth(420);
        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(24, 22, 24, 20);
        layout->setSpacing(12);

        auto header = new QHBoxLayout;
        auto icon = new QLabel(this);
        icon->setPixmap(windowIcon().pixmap(48, 48));
        header->addWidget(icon);
        header->setSpacing(14);
        auto summary = new QVBoxLayout;
        summary->setSpacing(4);
        auto title = new QLabel("YouTube Music", this);
        auto font = title->font();
        font.setBold(true);
        font.setPointSizeF(font.pointSizeF() * 1.35);
        title->setFont(font);
        summary->addWidget(title);
        status->setTextFormat(Qt::PlainText);
        status->setWordWrap(true);
        summary->addWidget(status);
        header->addLayout(summary, 1);
        layout->addLayout(header);

        auto output = new QLabel(file, this);
        output->setTextFormat(Qt::PlainText);
        output->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        output->setWordWrap(true);
        output->setAccessibleName("Cookie file");
        layout->addWidget(output);
        auto buttons = new QHBoxLayout;
        buttons->addWidget(refresh);
        buttons->addWidget(signIn);
        signIn->hide();
        buttons->addStretch();
        layout->addLayout(buttons);

        auto rule = new QFrame(this);
        rule->setFrameShape(QFrame::HLine);
        rule->setFrameShadow(QFrame::Sunken);
        layout->addWidget(rule);
        auto heading = new QLabel("Startup", this);
        auto bold = heading->font();
        bold.setBold(true);
        heading->setFont(bold);
        layout->addWidget(heading);
        addPreference(layout, "Start automatically when I log in", startup.atLogin(), &Startup::setAtLogin);
        addPreference(layout, "Start in the system tray", startup.inTray(), &Startup::setInTray);
        auto hint = new QLabel("The sign-in window opens even when the app is in the tray.", this);
        hint->setWordWrap(true);
        layout->addWidget(hint);
        layout->addStretch();
        auto footer = new QHBoxLayout;
        footer->addStretch();
        auto close = new QPushButton("Exit", this);
        footer->addWidget(close);
        layout->addLayout(footer);
        connect(close, &QPushButton::clicked, this, &QWidget::close);

        menu.addAction("Open", this, &ControlWindow::openWindow);
        menu.addAction("Exit", qApp, &QApplication::quit);
        tray.setContextMenu(&menu);
        connect(&tray, &QSystemTrayIcon::activated, this, [this](auto reason) {
            if (reason == QSystemTrayIcon::Trigger) openWindow();
        });
        const auto updateTray = [this, close] {
            const bool ready = trayAvailable();
            close->setText(ready ? "Hide to tray" : "Exit");
            if (!ready) show();
        };
        tray.show();
        if (!startup.inTray()) show();
        // Plasma can finish registering its tray just after an autostart launch.
        if (trayAvailable()) updateTray();
        else QTimer::singleShot(3000, this, updateTray);
    }

    void onRefresh(std::function<void()> action) {
        connect(refresh, &QPushButton::clicked, this, std::move(action));
    }

    void onSignIn(std::function<void()> action) {
        connect(signIn, &QPushButton::clicked, this, std::move(action));
    }

    bool confirmNewLogin() {
        return QMessageBox::question(this, "Sign in again",
            "Clear cookies in this companion’s browser and sign in again? "
            "The existing export will be kept until a complete session is available.",
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes;
    }

    void report(const QString &message, bool needsLogin, bool newLogin = false) {
        status->setText(message);
        signIn->setText(newLogin ? "Sign in again" : "Resume sign-in");
        signIn->setVisible(needsLogin);
        if (newLogin) openWindow();
        tray.setToolTip(windowTitle() + '\n' + message);
        qInfo().noquote() << message;
    }
};
