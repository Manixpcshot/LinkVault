#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QProcess>
#include <QString>

// Result of checking the latest GitHub release. Kept as a plain struct held by
// UpdateChecker (signals carry only the version string, so no metatype wiring).
struct UpdateInfo {
    QString version;      // "3.1" (tag without the leading "v")
    QString tag;          // "v3.1"
    QString name;         // release title
    QString notes;        // release body (markdown)
    QString pageUrl;      // html_url of the release
    QString setupUrl;     // browser_download_url of the Setup .exe asset (fresh installs)
    qint64 setupSize = 0; // bytes, 0 = unknown
    QString setupDigest;  // e.g. "sha256:<hex>" when the API provides it
    QString portableUrl;  // browser_download_url of the portable .zip asset (in-app updates)
    qint64 portableSize = 0;
    QString portableDigest;
    bool isValid() const { return !version.isEmpty(); }
};

// Checks GitHub Releases of Manixpcshot/LinkVault for a newer version.
// v3.3: updates happen fully in-app -- the portable zip is downloaded,
// extracted (system tar) and swapped over the running program's files by
// MainWindow, which then relaunches itself. No separate Setup wizard.
// The release contract (tag vX.Y, asset names, checksums) lives in RELEASING.md.
class UpdateChecker : public QObject {
    Q_OBJECT
public:
    explicit UpdateChecker(QObject* parent = nullptr);

    static QString currentVersion();                       // compile-time, from CMake project VERSION
    static bool isNewer(const QString& candidate, const QString& current);

    const UpdateInfo& lastUpdate() const { return m_last; }
    bool isChecking() const { return m_checkReply != nullptr; }
    bool isDownloading() const { return m_downloadReply != nullptr; }

    void check(bool manual);                               // async; result via signals below
    void downloadPortable(const UpdateInfo& info);         // async; progress + ready/failed via signals
    void downloadSetup(const UpdateInfo& info);            // silent-install fallback (non-writable install dir)
    void extractPortable(const QString& zipPath);          // async unzip via the system tar
    void cancelDownload();

signals:
    void updateAvailable(const QString& version, bool manual);  // newer release found (info in lastUpdate())
    void upToDate(bool manual);                            // check succeeded, nothing newer
    void checkFailed(const QString& error, bool manual);   // network/parse problem (silent when !manual)
    void downloadProgress(qint64 received, qint64 total);  // total = -1 when unknown
    void downloadReady(const QString& filePath);           // portable zip downloaded (and digest-verified if known)
    void downloadFailed(const QString& error);
    void extracted(const QString& dir);                    // zip unpacked; ready for the file swap
    void installFailed(const QString& error);              // extraction problem

private:
    void onCheckFinished();
    void onDownloadProgress(qint64 received, qint64 total);
    void onDownloadFinished();
    bool verifyDigest(const QString& path, const QString& digest) const;
    QNetworkRequest makeRequest(const QUrl& url) const;

    void onExtractFinished(int exitCode, QProcess::ExitStatus status);

    QNetworkAccessManager m_nam;
    QNetworkReply* m_checkReply = nullptr;
    QNetworkReply* m_downloadReply = nullptr;
    class QFile* m_downloadFile = nullptr;
    QProcess* m_extractProc = nullptr;
    UpdateInfo m_last;
    bool m_manual = false;
    QString m_downloadDest;
    QString m_downloadDigest;
    QString m_extractDest;
};
