#include "updater.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QUrl>
#include <QVersionNumber>

#ifndef LINKVAULT_VERSION
#  define LINKVAULT_VERSION "3.1"   // fallback; CMake injects the real one from project(VERSION ...)
#endif

namespace {
// The repo that publishes releases. The auto-updater follows the same
// contract RELEASING.md defines for the release workflow (tag vX.Y,
// assets "LinkVault-Setup-<version>.exe" and the portable zip).
const char* kRepo = "Manixpcshot/LinkVault";
const char* kLatestUrl = "https://api.github.com/repos/Manixpcshot/LinkVault/releases/latest";
const QByteArray kUA = "LinkVault-Updater";
} // namespace

UpdateChecker::UpdateChecker(QObject* parent) : QObject(parent) {}

QString UpdateChecker::currentVersion() { return QStringLiteral(LINKVAULT_VERSION); }

bool UpdateChecker::isNewer(const QString& candidate, const QString& current) {
    const QVersionNumber c = QVersionNumber::fromString(candidate);
    const QVersionNumber cur = QVersionNumber::fromString(current);
    if (c.isNull() || cur.isNull()) return candidate != current;
    return c > cur;
}

QNetworkRequest UpdateChecker::makeRequest(const QUrl& url) const {
    QNetworkRequest r(url);
    r.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("%1/%2").arg(QString::fromLatin1(kUA), currentVersion()));
    r.setRawHeader("Accept", "application/vnd.github+json");
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    r.setTransferTimeout(15000);
    return r;
}

void UpdateChecker::check(bool manual) {
    if (m_checkReply) return;                    // one check at a time
    m_manual = manual;
    m_checkReply = m_nam.get(makeRequest(QUrl(QLatin1String(kLatestUrl))));
    connect(m_checkReply, &QNetworkReply::finished, this, &UpdateChecker::onCheckFinished);
}

void UpdateChecker::onCheckFinished() {
    QNetworkReply* reply = m_checkReply;
    m_checkReply = nullptr;
    const bool manual = m_manual;
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        emit checkFailed(reply->errorString(), manual);
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
    const QJsonObject root = doc.object();
    QString tag = root.value("tag_name").toString();
    if (tag.startsWith('v') || tag.startsWith('V')) tag = tag.mid(1);
    if (tag.isEmpty() || root.value("draft").toBool(false)) {
        emit checkFailed(QStringLiteral("پاسخ گیت‌هاب قابل خواندن نبود"), manual);
        return;
    }
    if (!isNewer(tag, currentVersion())) {
        emit upToDate(manual);
        return;
    }

    UpdateInfo info;
    info.version = tag;
    info.tag = "v" + tag;
    info.name = root.value("name").toString();
    info.notes = root.value("body").toString();
    info.pageUrl = root.value("html_url").toString();
    if (info.pageUrl.isEmpty())
        info.pageUrl = QStringLiteral("https://github.com/%1/releases/tag/%2").arg(QLatin1String(kRepo), info.tag);

    const QJsonArray assets = root.value("assets").toArray();
    for (const QJsonValue& a : assets) {
        const QJsonObject asset = a.toObject();
        const QString name = asset.value("name").toString();
        const QString url = asset.value("browser_download_url").toString();
        if (url.isEmpty()) continue;
        const bool isExe = name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive);
        const bool isZip = name.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive);
        if (isExe && name.contains(QStringLiteral("Setup"), Qt::CaseInsensitive)
            && info.setupUrl.isEmpty()) {
            info.setupUrl = url;
            info.setupSize = asset.value("size").toVariant().toLongLong();
            info.setupDigest = asset.value("digest").toString();
        } else if (isZip && name.contains(QStringLiteral("portable"), Qt::CaseInsensitive)
                   && info.portableUrl.isEmpty()) {
            info.portableUrl = url;
        }
    }

    m_last = info;
    emit updateAvailable(info.version, manual);
}

void UpdateChecker::downloadSetup(const UpdateInfo& info) {
    if (m_downloadReply || info.setupUrl.isEmpty()) return;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    m_downloadDest = dir + QStringLiteral("/LinkVault-Setup-%1.exe").arg(info.version);
    m_downloadDigest = info.setupDigest;
    QFile::remove(m_downloadDest);                       // stale installer from an earlier attempt
    m_downloadFile = new QFile(m_downloadDest, this);
    if (!m_downloadFile->open(QIODevice::WriteOnly)) {
        delete m_downloadFile;
        m_downloadFile = nullptr;
        emit downloadFailed(QStringLiteral("فایل موقت ساخته نشد"));
        return;
    }
    m_downloadReply = m_nam.get(makeRequest(QUrl(info.setupUrl)));
    connect(m_downloadReply, &QNetworkReply::downloadProgress, this, &UpdateChecker::onDownloadProgress);
    connect(m_downloadReply, &QNetworkReply::readyRead, this, [this] {
        if (m_downloadFile && m_downloadReply) m_downloadFile->write(m_downloadReply->readAll());
    });
    connect(m_downloadReply, &QNetworkReply::finished, this, &UpdateChecker::onDownloadFinished);
}

void UpdateChecker::onDownloadProgress(qint64 received, qint64 total) {
    emit downloadProgress(received, total);
}

void UpdateChecker::cancelDownload() {
    if (m_downloadReply) m_downloadReply->abort();       // finished() still runs and cleans up
}

void UpdateChecker::onDownloadFinished() {
    QNetworkReply* reply = m_downloadReply;
    m_downloadReply = nullptr;
    reply->deleteLater();
    if (m_downloadFile && reply->error() == QNetworkReply::NoError)
        m_downloadFile->write(reply->readAll());   // anything not yet delivered via readyRead
    if (m_downloadFile) {
        m_downloadFile->flush();
        m_downloadFile->close();
        delete m_downloadFile;
        m_downloadFile = nullptr;
    }
    const QString path = m_downloadDest;
    const bool aborted = reply->error() == QNetworkReply::OperationCanceledError;
    if (reply->error() != QNetworkReply::NoError || !QFileInfo::exists(path)
        || QFileInfo(path).size() == 0) {
        QFile::remove(path);
        if (!aborted) emit downloadFailed(reply->errorString());
        return;
    }
    if (!m_downloadDigest.isEmpty() && !verifyDigest(path, m_downloadDigest)) {
        QFile::remove(path);
        emit downloadFailed(QStringLiteral("صحت فایل دانلودشده تأیید نشد (چک‌سام)"));
        return;
    }
    emit downloadReady(path);
}

bool UpdateChecker::verifyDigest(const QString& path, const QString& digest) const {
    // GitHub reports asset digests as "sha256:<hex>"; anything else is ignored upstream.
    const QString hex = digest.section(':', 1);
    if (hex.isEmpty()) return true;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&f)) return false;
    return QString::fromLatin1(hash.result().toHex()).compare(hex, Qt::CaseInsensitive) == 0;
}
