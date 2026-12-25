#pragma once
#include <QHash>
#include <QObject>
#include <QString>
#include "bookmark.h"

class QNetworkAccessManager;
class QNetworkReply;
class QNetworkRequest;

// WebDAV transport for the same LinkVault-sync.json document the folder sync
// writes (v3.2). Talks to any WebDAV server (Nextcloud, ownCloud, Apache mod_dav):
//   PUT/GET  <base>LinkVault-sync.json
//   PUT/GET  <base>thumbs/<fileName>
// HTTP Basic auth from the user's own credentials. Thumbnails are pushed once
// per (name,size) and pulled only when missing locally.
class WebDavSync : public QObject {
    Q_OBJECT
public:
    explicit WebDavSync(QObject* parent = nullptr);
    void setCredentials(const QString& baseUrl, const QString& user, const QString& password);
    bool configured() const { return !m_base.isEmpty(); }
    QString baseUrl() const { return m_base; }
    QString statusText() const { return m_status; }

    void pull();                                   // GET json (+missing thumbs) -> remoteReady
    void push(const QList<Bookmark>& items, const QList<Collection>& collections,
              const QHash<QString, qint64>& deleted);

signals:
    void remoteReady(const QList<Bookmark>& items, const QList<Collection>& collections,
                     const QHash<QString, qint64>& deleted);
    void statusChanged(const QString& text);

private:
    QString fileUrl(const QString& rel) const;
    QNetworkRequest makeRequest(const QString& url) const;
    void setStatus(const QString& text);
    void onPullFinished(QNetworkReply* reply);
    void fetchThumbsThenEmit(QList<Bookmark>& items);
    void putNextThumb();

    QNetworkAccessManager* m_nam = nullptr;
    QString m_base, m_user, m_pass, m_status;
    QByteArray m_lastHash;                          // body hash of last pushed/pulled doc
    QHash<QString, qint64> m_pushedThumbs;          // fileName -> size already uploaded

    // pull-in-progress state
    QList<Bookmark> m_pullItems;
    QList<Collection> m_pullCols;
    QHash<QString, qint64> m_pullDeleted;
    QStringList m_pullQueue;                        // thumb file names still to fetch
    int m_pullDone = 0;

    // push-in-progress state
    qint64 m_pushSeq = 0;
    QStringList m_pushQueue;                        // local paths to upload
};
