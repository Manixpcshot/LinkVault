#include "webdav.h"
#include <QByteArray>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSysInfo>
#include <QUrl>

WebDavSync::WebDavSync(QObject* parent) : QObject(parent) { m_nam = new QNetworkAccessManager(this); }

void WebDavSync::setCredentials(const QString& baseUrl, const QString& user, const QString& password) {
    m_base = baseUrl.trimmed();
    if (!m_base.isEmpty() && !m_base.endsWith(QLatin1Char('/'))) m_base += QLatin1Char('/');
    m_user = user;
    m_pass = password;
    m_lastHash.clear();
    m_pushedThumbs.clear();
    if (m_base.isEmpty()) setStatus(QString());
}

QString WebDavSync::fileUrl(const QString& rel) const {
    return QUrl(m_base + rel).toString(QUrl::FullyEncoded);
}

QNetworkRequest WebDavSync::makeRequest(const QString& url) const {
    QNetworkRequest req{QUrl(url)};
    req.setTransferTimeout(30000);
    if (!m_user.isEmpty() || !m_pass.isEmpty())
        req.setRawHeader("Authorization", "Basic " + QByteArray((m_user + ":" + m_pass).toUtf8()).toBase64());
    req.setHeader(QNetworkRequest::UserAgentHeader, "LinkVault/" + QCoreApplication::applicationVersion());
    return req;
}

void WebDavSync::setStatus(const QString& text) {
    if (text == m_status) return;
    m_status = text;
    emit statusChanged(text);
}

// ---------------------------------------------------------------- pull ----

void WebDavSync::pull() {
    if (!configured()) return;
    auto* reply = m_nam->get(makeRequest(fileUrl(QStringLiteral("LinkVault-sync.json"))));
    connect(reply, &QNetworkReply::finished, this, [this, reply] { onPullFinished(reply); });
}

void WebDavSync::onPullFinished(QNetworkReply* reply) {
    reply->deleteLater();
    if (!configured()) return;
    const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() != QNetworkReply::NoError || code == 404) {
        // first use (or empty server): push what we have so other devices can pull it
        setStatus(code == 404 ? QString("روی سرور فایلی نیست — بعد از اولین تغییر ساخته می‌شه")
                              : QString("WebDAV: خطا در دریافت (%1)").arg(int(reply->error())));
        return;
    }
    const QByteArray data = reply->readAll();
    const QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isObject() || doc.object()[QLatin1String("app")].toString() != QLatin1String("LinkVault")) {
        setStatus("WebDAV: پاسخ سرور قابل خواندن نیست");
        return;
    }
    const QJsonObject root = doc.object();
    const QJsonArray items = root[QLatin1String("bookmarks")].toArray();
    const QJsonArray cols = root[QLatin1String("collections")].toArray();
    const QJsonObject del = root[QLatin1String("deleted")].toObject();

    const QByteArray body = QJsonDocument(QJsonObject{{"b", items}, {"c", cols}, {"d", del}}).toJson(QJsonDocument::Compact);
    const QByteArray hash = QCryptographicHash::hash(body, QCryptographicHash::Sha1);
    if (hash == m_lastHash) return;                    // identical to what we pushed/pulled
    m_lastHash = hash;

    m_pullItems.clear();
    m_pullCols.clear();
    m_pullDeleted.clear();
    m_pullQueue.clear();
    m_pullDone = 0;
    for (const auto& v : items) {
        Bookmark b = Bookmark::fromJson(v.toObject());
        if (b.id.isEmpty() || b.url.isEmpty()) continue;
        m_pullItems << b;
    }
    for (const auto& v : cols) {
        Collection c = Collection::fromJson(v.toObject());
        if (!c.id.isEmpty()) m_pullCols << c;
    }
    for (auto it = del.begin(); it != del.end(); ++it)
        m_pullDeleted.insert(it.key(), it.value().toString().toLongLong());

    fetchThumbsThenEmit(m_pullItems);
}

void WebDavSync::fetchThumbsThenEmit(QList<Bookmark>& items) {
    const QString localThumbs = Storage::thumbsDir();
    QDir().mkpath(localThumbs);
    QStringList missing;
    for (const Bookmark& b : items) {
        for (const QString* field : {&b.imagePath, &b.iconPath}) {
            if (field->isEmpty()) continue;
            const QString name = QFileInfo(*field).fileName();
            if (!QFile::exists(localThumbs + "/" + name) && !missing.contains(name)) missing << name;
        }
    }
    m_pullQueue = missing;
    if (m_pullQueue.isEmpty()) {
        QList<Bookmark> out;
        for (Bookmark b : m_pullItems) {
            auto resolve = [&](QString& field) {
                if (field.isEmpty()) return;
                const QString local = localThumbs + "/" + QFileInfo(field).fileName();
                field = QFile::exists(local) ? local : QString();
            };
            resolve(b.imagePath);
            resolve(b.iconPath);
            b.archivePath.clear();                     // machine-local
            out << b;
        }
        emit remoteReady(out, m_pullCols, m_pullDeleted);
        setStatus(QString("WebDAV: سینک شد (%1)").arg(QDateTime::currentDateTime().toString("HH:mm")));
        return;
    }
    // fetch sequentially, then resolve + emit
    auto* step = new std::function<void()>;
    *step = [this, step] {
        if (m_pullQueue.isEmpty()) {
            delete step;
            const QString localThumbs = Storage::thumbsDir();
            QList<Bookmark> out;
            for (Bookmark b : m_pullItems) {
                auto resolve = [&](QString& field) {
                    if (field.isEmpty()) return;
                    const QString local = localThumbs + "/" + QFileInfo(field).fileName();
                    field = QFile::exists(local) ? local : QString();
                };
                resolve(b.imagePath);
                resolve(b.iconPath);
                b.archivePath.clear();
                out << b;
            }
            emit remoteReady(out, m_pullCols, m_pullDeleted);
            setStatus(QString("WebDAV: سینک شد (%1)").arg(QDateTime::currentDateTime().toString("HH:mm")));
            return;
        }
        const QString name = m_pullQueue.takeFirst();
        auto* reply = m_nam->get(makeRequest(fileUrl(QStringLiteral("thumbs/") + QString::fromUtf8(QUrl::toPercentEncoding(name)))));
        connect(reply, &QNetworkReply::finished, this, [this, reply, name, step] {
            reply->deleteLater();
            if (reply->error() == QNetworkReply::NoError) {
                QFile f(Storage::thumbsDir() + "/" + name);
                if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    f.write(reply->readAll());
                    f.close();
                }
            }
            (*step)();
        });
    };
    (*step)();
}

// ---------------------------------------------------------------- push ----

void WebDavSync::push(const QList<Bookmark>& items, const QList<Collection>& collections,
                      const QHash<QString, qint64>& deleted) {
    if (!configured()) return;
    QJsonArray arr;
    QStringList thumbPaths;
    for (const Bookmark& b : items) {
        QJsonObject o = b.toJson();
        o.remove("archive");                            // local machine file
        auto ship = [&](const QString& path, const char* key) {
            if (path.isEmpty() || !QFile::exists(path)) { o.remove(key); return; }
            const QString name = QFileInfo(path).fileName();
            o[key] = name;                              // filename travels in the JSON
            const qint64 size = QFileInfo(path).size();
            if (m_pushedThumbs.value(name) != size && !thumbPaths.contains(path)) thumbPaths << path;
        };
        ship(b.imagePath, "image");
        ship(b.iconPath, "icon");
        arr.append(o);
    }
    QJsonArray cols;
    for (const Collection& c : collections) cols.append(c.toJson());
    QJsonObject del;
    for (auto it = deleted.begin(); it != deleted.end(); ++it) del[it.key()] = QString::number(it.value());

    const QByteArray body = QJsonDocument(QJsonObject{{"b", arr}, {"c", cols}, {"d", del}}).toJson(QJsonDocument::Compact);
    const QByteArray hash = QCryptographicHash::hash(body, QCryptographicHash::Sha1);
    m_lastHash = hash;                                  // remember before the async round-trip

    QJsonObject root;
    root["app"] = "LinkVault";
    root["version"] = 3;
    root["bookmarks"] = arr;
    root["collections"] = cols;
    root["deleted"] = del;
    root["device"] = QSysInfo::machineHostName();
    root["written"] = QString::number(QDateTime::currentSecsSinceEpoch());

    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    const qint64 seq = ++m_pushSeq;
    QNetworkRequest req = makeRequest(fileUrl(QStringLiteral("LinkVault-sync.json")));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    auto* reply = m_nam->put(req, bytes);
    connect(reply, &QNetworkReply::finished, this, [this, reply, seq, thumbPaths] {
        reply->deleteLater();
        if (seq != m_pushSeq) return;                   // superseded by a newer push
        if (reply->error() != QNetworkReply::NoError) {
            setStatus(QString("WebDAV: خطا در ارسال (%1)").arg(int(reply->error())));
            return;
        }
        setStatus(QString("WebDAV: سینک شد (%1)").arg(QDateTime::currentDateTime().toString("HH:mm")));
        m_pushQueue = thumbPaths;
        putNextThumb();
    });
}

void WebDavSync::putNextThumb() {
    if (m_pushQueue.isEmpty() || !configured()) return;
    const QString path = m_pushQueue.takeFirst();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { putNextThumb(); return; }
    const QByteArray data = f.readAll();
    f.close();
    const QString name = QFileInfo(path).fileName();
    QNetworkRequest req = makeRequest(fileUrl(QStringLiteral("thumbs/") + QString::fromUtf8(QUrl::toPercentEncoding(name))));
    auto* reply = m_nam->put(req, data);
    connect(reply, &QNetworkReply::finished, this, [this, reply, name, size = qint64(data.size())] {
        reply->deleteLater();
        if (reply->error() == QNetworkReply::NoError) m_pushedThumbs[name] = size;
        putNextThumb();
    });
}
