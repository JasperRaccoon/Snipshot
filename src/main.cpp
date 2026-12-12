#include "capture.h"
#include "output.h"
#include "panel.h"
#include "selector.h"

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFileDialog>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QMessageBox>
#include <QMimeData>
#include <QPointer>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>
#include <QThreadPool>
#include <QTimer>
#include <QToolTip>
#include <QX11Info>

namespace {
QScreen *currentScreen() {
    auto screen = QGuiApplication::screenAt(QCursor::pos());
    return screen ? screen : QGuiApplication::primaryScreen();
}

QString chooseFile(QWidget *parent, const QString &name) {
    QSettings settings;
    QString folder = settings.value("lastFolder", QStandardPaths::writableLocation(
                                        QStandardPaths::PicturesLocation)).toString();
    if (!QDir(folder).exists()) folder = QDir::homePath();
    QFileDialog dialog(parent, "Save screenshot", QDir(folder).filePath(name), "PNG image (*.png)");
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix("png");
    if (!dialog.exec()) return {};
    QString path = dialog.selectedFiles().value(0);
    if (!path.endsWith(".png", Qt::CaseInsensitive)) {
        path += ".png";
        if (QFileInfo::exists(path) && QMessageBox::question(parent, "Replace image?",
                path + " already exists. Replace it?", QMessageBox::Yes | QMessageBox::No,
                QMessageBox::No) != QMessageBox::Yes) return {};
    }
    settings.setValue("lastFolder", QFileInfo(path).absolutePath());
    return path;
}

class App : public QObject {
    QPointer<Selector> selector;
    QPointer<Panel> panel;
    QPointer<QWidget> toast;
    QRect available;
    bool saving = false;
    bool pending = false;
    Shortcuts shortcuts{[this](Mode mode) { start(mode); }};

    void notify(const QString &message, bool error = false) {
        if (toast) toast->close();
        toast = showToast(available, message, error);
    }

    void save(Panel *view, Png png, QString name, QString path) {
        saving = true;
        view->setBusy(true);
        // Keep disk access and compression off the event loop, even for a slow mount.
        QThreadPool::globalInstance()->start([this, png, name, path] {
            auto result = writePng(png.get(), name, path);
            QMetaObject::invokeMethod(this, [this, result] {
                saving = false;
                if (!result.error.isEmpty()) {
                    if (panel) panel->setBusy(false);
                    QMessageBox::warning(panel, "Could not save screenshot", result.error);
                    return;
                }
                if (panel) panel->close();
                notify("Saved to " + QFileInfo(result.path).dir().dirName());
            });
        });
    }

    void preview(const QImage &image, Mode mode) {
        if (image.isNull()) { notify("Capture failed", true); return; }
        available = currentScreen()->availableGeometry();
        panel = new Panel(image, mode, available);
        auto view = panel.data();
        view->choose = [this, view, image, name = suggestedName(), png = preparePng(image)](Action action) {
            switch (action) {
            case Action::Dismiss:
                view->close();
                break;
            case Action::Copy: {
                // Offer the precompressed PNG to X11 clients, without blocking
                // an immediate Copy if the background encoder is still busy.
                auto mime = new QMimeData;
                if (png.wait_for(std::chrono::seconds(0)) == std::future_status::ready && !png.get().isEmpty())
                    mime->setData("image/png", png.get());
                else
                    mime->setImageData(image);
                qApp->clipboard()->setMimeData(mime);
                if (!qApp->clipboard()->ownsClipboard()) {
                    notify("Clipboard unavailable", true);
                    return;
                }
                view->close();
                notify("Copied to clipboard");
                break;
            }
            case Action::SaveAs: {
                auto path = chooseFile(view, name);
                if (path.isEmpty()) { view->activateWindow(); return; }
                save(view, png, name, path);
                break;
            }
            case Action::Save:
                save(view, png, name, {});
                break;
            }
        };
        view->show();
        view->raise();
        view->activateWindow();
    }

    void take(Mode mode) {
        pending = false;
        auto screen = currentScreen();
        available = screen->availableGeometry();
        auto bounds = desktopBounds();
        if (mode == Mode::Screen) bounds = screen->geometry();
        if (mode == Mode::Window) {
            bounds = activeWindowBounds();
            if (bounds.isEmpty()) { notify("No active window to capture", true); return; }
        }
        auto image = capture(bounds);
        if (mode != Mode::Region || image.isNull()) { preview(image, mode); return; }
        selector = new Selector(std::move(image), bounds, available);
        selector->selected = [this](QImage crop) { preview(crop, Mode::Region); };
        selector->start();
    }

    void start(Mode mode) {
        if (pending || saving || qApp->activeModalWidget()) return;
        bool visible = (panel && panel->isVisible()) || (toast && toast->isVisible())
                       || (selector && selector->isVisible()) || QToolTip::isVisible();
        if (visible) {
            if (toast) toast->close();
            if (selector) selector->close();
            if (panel) panel->close();
            QToolTip::hideText();
            pending = true;
            // Only retakes need to let the compositor remove the previous UI.
            QTimer::singleShot(45, this, [this, mode] { take(mode); });
        } else take(mode);
    }

public:
    QByteArray request(const QByteArray &command) {
        if (command == "--status") return shortcuts.status();
        if (command == "--quit") {
            if (saving || qApp->activeModalWidget()) return "Busy saving a screenshot\n";
            QTimer::singleShot(0, qApp, &QCoreApplication::quit);
        }
        for (auto binding : bindings) {
            if (command == binding.command) {
                QX11Info::setAppUserTime(QX11Info::getTimestamp());
                start(binding.mode);
            }
        }
        return "OK\n";
    }
};

int dispatch(const QString &socket, const QByteArray &command) {
    QLocalSocket client;
    client.connectToServer(socket);
    if (!client.waitForConnected(1500)) {
        QTextStream(stderr) << "Snipshot is not running on this display.\n";
        return 1;
    }
    client.write(command + '\n');
    if (!client.waitForReadyRead(3000)) return 1;
    auto answer = client.readAll();
    if (answer != "OK\n") QTextStream(stdout) << answer;
    return answer == "OK\n" || command == "--status" ? 0 : 1;
}
}

int main(int argc, char **argv) {
    QByteArray command = argc > 1 ? argv[1] : "--region";
    bool valid = command == "--daemon" || command == "--quit" || command == "--status"
                 || command == "--benchmark";
    for (auto binding : bindings) valid |= command == binding.command;
    if (!valid || argc > 2) {
        QTextStream(stdout) << "Usage: snipshot [--region | --full | --screen | --window | "
                              "--daemon | --status | --quit | --benchmark]\n";
        return command == "--help" ? 0 : 2;
    }
    if (qEnvironmentVariableIsEmpty("DISPLAY") || qgetenv("XDG_SESSION_TYPE") == "wayland") {
        QTextStream(stderr) << "Snipshot requires an X11 desktop.\n";
        return 1;
    }
    // XCB and the selector must agree on physical pixel coordinates.
    qputenv("QT_QPA_PLATFORM", "xcb");
    qputenv("QT_SCALE_FACTOR", "1");
    qunsetenv("QT_SCREEN_SCALE_FACTORS");
    QApplication::setAttribute(Qt::AA_DisableHighDpiScaling);
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    app.setFallbackSessionManagementEnabled(false);
    app.setApplicationName("Snipshot");
    app.setOrganizationName("Snipshot");
    app.setDesktopFileName("snipshot");
    if (command == "--benchmark") return benchmark();

    const auto socket = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)
                        + "/snipshot-" + QString::fromLatin1(qgetenv("DISPLAY").toHex());
    QLockFile lock(socket + ".lock");
    lock.setStaleLockTime(0);
    if (command == "--status" || command == "--quit" || !lock.tryLock())
        return dispatch(socket, command);

    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(socket);
    if (!server.listen(socket)) {
        QTextStream(stderr) << server.errorString() << '\n';
        return 1;
    }
    App controller;
    QObject::connect(&server, &QLocalServer::newConnection, [&] {
        while (auto peer = server.nextPendingConnection()) {
            peer->setReadBufferSize(64);
            QObject::connect(peer, &QLocalSocket::readyRead, peer, [peer, &controller] {
                if (!peer->canReadLine()) return;
                peer->write(controller.request(peer->readLine().trimmed()));
                peer->disconnectFromServer();
            });
            QObject::connect(peer, &QLocalSocket::disconnected, peer, &QObject::deleteLater);
            QTimer::singleShot(5000, peer, &QLocalSocket::deleteLater);
        }
    });
    controller.request(command);
    if (command == "--daemon") prepareCapture();
    auto exitCode = app.exec();
    QThreadPool::globalInstance()->waitForDone();
    return exitCode;
}
