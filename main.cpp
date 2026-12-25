#include <QApplication>
#include <QFont>
#include <QIcon>
#include <QLocalServer>
#include <QLocalSocket>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QThread>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>
#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif
#include "mainwindow.h"
#include "updater.h"
#include "autostart.h"

namespace {

// Extracts an "add bookmark" deep-link request from the command line:
//   lv://add?url=...&title=...&collection=...
//   --url <url> [--title <t>] [--collection <c>]
// Returns false when the launch carries no add request.
bool parseAddRequest(const QStringList& args, QString& url, QString& title, QString& collection) {
    url.clear(); title.clear(); collection.clear();
    for (int i = 0; i < args.size(); ++i) {
        const QString& a = args.at(i);
        if (a.startsWith(QStringLiteral("lv://"))) {
            const QUrl u(a);
            if (u.host() != QLatin1String("add")) continue;
            const QUrlQuery q(u);
            url = q.queryItemValue("url");
            title = q.queryItemValue("title");
            if (title.isEmpty()) title = q.queryItemValue("name");
            collection = q.queryItemValue("collection");
            return !url.isEmpty();
        }
        if (a == QStringLiteral("--url") && i + 1 < args.size()) url = args.at(++i);
        else if (a == QStringLiteral("--title") && i + 1 < args.size()) title = args.at(++i);
        else if (a == QStringLiteral("--collection") && i + 1 < args.size()) collection = args.at(++i);
    }
    return !url.isEmpty();
}

QString encodeField(const QString& s) { return QString::fromUtf8(QUrl::toPercentEncoding(s)); }

// Registers the lv:// URL protocol for the current user (no admin rights needed),
// so browsers/extensions can open lv://add?url=... and land in Quick Add.
void registerProtocol() {
#ifdef Q_OS_WIN
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\lv"), QSettings::NativeFormat);
    reg.setValue(QStringLiteral("."), QStringLiteral("URL:LinkVault Bookmark Protocol"));
    reg.setValue(QStringLiteral("URL Protocol"), QString());
    const QString exe = "\"" + QCoreApplication::applicationFilePath().replace(QLatin1Char('/'), QLatin1Char('\\')) + "\" \"%1\"";
    reg.setValue(QStringLiteral("shell/open/command/."), exe);
#endif
}

} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName("LinkVault");
    app.setApplicationVersion(UpdateChecker::currentVersion());
    app.setOrganizationName("LinkVault");
    app.setWindowIcon(QIcon(":/icon.png"));
    app.setLayoutDirection(Qt::RightToLeft);
    app.setQuitOnLastWindowClosed(false);      // tray / popups decide when we quit (MainWindow::quitApp)

    QString addUrl, addTitle, addCollection;
    const bool hasAdd = parseAddRequest(app.arguments().mid(1), addUrl, addTitle, addCollection);
    const bool updatedLaunch = app.arguments().contains(QStringLiteral("--lv-updated"));

    registerProtocol();

    // single instance: a second launch just brings the open window forward
    // (prevents two copies overwriting each other's bookmarks)
    const QString key = "LinkVault-" + qEnvironmentVariable("USERNAME", qEnvironmentVariable("USER"));
    {
        QLocalSocket probe;
        probe.connectToServer(key);
        if (probe.waitForConnected(300)) {
            if (updatedLaunch) {
                // in-app self-update: the previous instance is still swapping
                // files and shutting down. Wait for its local server to vanish
                // (up to ~6 s) instead of telling it to "show".
                QElapsedTimer timer;
                timer.start();
                while (timer.elapsed() < 6000) {
                    QCoreApplication::processEvents();
                    QThread::msleep(150);
                    QLocalSocket again;
                    again.connectToServer(key);
                    if (!again.waitForConnected(200)) break;
                }
            } else {
                if (hasAdd) {
                    const QString payload = QString("add\t%1\t%2\t%3").arg(encodeField(addUrl), encodeField(addTitle), encodeField(addCollection));
                    probe.write(payload.toUtf8());
                } else {
                    probe.write("show");
                }
                probe.waitForBytesWritten(300);
                return 0;
            }
        }
    }

    // first instance from here on: clear any "*.lvold" backups an interrupted
    // self-update left in the install folder, plus stale extraction folders
    {
        const QString appDir = QCoreApplication::applicationDirPath();
        QDirIterator it(appDir, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            if (path.endsWith(QStringLiteral(".lvold"))) QFile::remove(path);
        }
        const QDir temp(QStandardPaths::writableLocation(QStandardPaths::TempLocation));
        for (const QString& name : temp.entryList({QStringLiteral("LinkVault-update-*")}, QDir::Dirs))
            QDir(temp.filePath(name)).removeRecursively();
    }

    QFont f;
    f.setFamilies({"Vazirmatn", "Vazir", "Segoe UI", "Tahoma"});
    f.setPixelSize(14);
    app.setFont(f);

    if (AutoStart::isEnabled()) AutoStart::setEnabled(true);   // keep path current if exe moved

    MainWindow w;

    QLocalServer::removeServer(key);
    QLocalServer server;
    server.listen(key);
    QObject::connect(&server, &QLocalServer::newConnection, &w, [&] {
        while (QLocalSocket* c = server.nextPendingConnection()) {
            QObject::connect(c, &QLocalSocket::disconnected, c, &QObject::deleteLater);
            const QString msg = QString::fromUtf8(c->readAll()).trimmed();
            if (msg.startsWith(QStringLiteral("add\t"))) {
                const QStringList parts = msg.split(QLatin1Char('\t'));
                auto dec = [](const QString& part) { return QUrl::fromPercentEncoding(part.toUtf8()); };
                w.handleExternalAdd(dec(parts.value(1)), dec(parts.value(2)), dec(parts.value(3)));
            } else {
                w.bringToFront();
            }
        }
    });

    // started by Windows at login with "close to tray" on: stay quietly in the tray
    const bool background = app.arguments().contains("--background") && QSettings().value("closeToTray", false).toBool();
    if (!background) w.show();
    if (hasAdd) w.handleExternalAdd(addUrl, addTitle, addCollection);
    return app.exec();
}
