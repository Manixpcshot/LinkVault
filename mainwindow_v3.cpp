// LinkVault v3 features for MainWindow: collections, link health, reminders, tray,
// global hotkeys + Quick Add + Command Palette, Mica-style material and folder sync.
#include "mainwindow.h"
#include "autostart.h"
#include "backdrop.h"
#include "card.h"
#include "dialogs.h"
#include "browser.h"
#include "hotkey.h"
#include "linkchecker.h"
#include "settingspage.h"
#include "theme.h"
#include "titlebar.h"
#include "widgets.h"
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCryptographicHash>
#include <QThread>
#include <QDateTime>
#include <QDesktopServices>
#include <QFileDialog>
#include <QMenu>
#include <QMessageBox>
#include <QAbstractButton>
#include <QPushButton>
#include <QProgressDialog>
#include <QPainter>
#include <QPixmap>
#include <QIcon>
#include <QGuiApplication>
#include <QScreen>
#include <QSettings>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QNetworkAccessManager>
#include <QDirIterator>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QUrl>
#include <QUuid>
#include <algorithm>
#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

namespace {
QString normQ(QString s) {
    s = s.toLower();
    s.replace(QChar(0x064A), QChar(0x06CC));
    s.replace(QChar(0x0643), QChar(0x06A9));
    s.remove(QChar(0x200C));
    return s;
}
qint64 nowSecs() { return QDateTime::currentSecsSinceEpoch(); }
QString urlKey(const QString& u) { return QUrl(u).adjusted(QUrl::StripTrailingSlash).toString(); }

// later lambdas: actions from a card menu must not touch cards while the menu is still unwinding
template <typename F> void later(QObject* ctx, F f) { QTimer::singleShot(0, ctx, f); }

QString wallpaperPath() {
#ifdef Q_OS_WIN
    wchar_t buf[MAX_PATH * 2] = {};
    if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH * 2, buf, 0)) {
        const QString p = QString::fromWCharArray(buf);
        if (!p.isEmpty() && QFile::exists(p)) return p;
    }
    // slideshow / Spotlight: Windows keeps the current picture here
    const QString t = QDir::fromNativeSeparators(qEnvironmentVariable("APPDATA"))
                      + "/Microsoft/Windows/Themes/TranscodedWallpaper";
    if (QFile::exists(t)) return t;
#endif
    return {};
}
} // namespace

// ============================== persistence ==============================

QByteArray MainWindow::itemHash(const Bookmark& b) const {
    QJsonObject o = b.toJson();
    o.remove("modified");
    o.remove("checkedAt");          // a routine link check is not a user change
    return QCryptographicHash::hash(QJsonDocument(o).toJson(QJsonDocument::Compact), QCryptographicHash::Md5);
}

void MainWindow::rehash() {
    m_hashes.clear();
    for (const Bookmark& b : std::as_const(m_items)) m_hashes.insert(b.id, itemHash(b));
}

void MainWindow::persist() {
    const qint64 now = nowSecs();
    for (Bookmark& b : m_items) {
        const QByteArray h = itemHash(b);
        auto it = m_hashes.find(b.id);
        if (it == m_hashes.end() || it.value() != h) {
            b.modified = now;
            m_hashes.insert(b.id, h);
        }
    }
    for (auto it = m_deleted.begin(); it != m_deleted.end();)          // forget tombstones after 90 days
        it = (now - it.value() > 90LL * 86400) ? m_deleted.erase(it) : std::next(it);
    Storage::save(m_items);
    Storage::saveCollections(m_collections);
    Storage::saveDeleted(m_deleted);
    if (m_sync) m_sync->schedule();
    if (m_webdavTimer) m_webdavTimer->start();     // debounced WebDAV push (no-op when unconfigured)
}

SettingsState MainWindow::settingsState() const {
    SettingsState s;
    s.themeMode = m_themeMode;
    s.accent = m_accent;
    s.internalBrowser = m_internalBrowser;
    s.autoArchive = m_autoArchive;
    s.bgScheme = m_bgScheme;
    s.radius = m_radius;
    s.autoStart = AutoStart::isEnabled();
    s.animations = Theme::animations();
    s.minimizeOnOpen = m_minimizeOnOpen;
    s.useClipboard = m_useClipboard;
    s.mica = m_mica;
    s.micaSupported = micaSupported();
    s.closeToTray = m_closeToTray;
    s.linkCheck = m_linkCheck;
    s.autoUpdate = m_autoUpdate;
    s.appVersion = UpdateChecker::currentVersion();
    s.updateStatus = m_updateStatus;
    s.hotkeysSupported = GlobalHotkeys::isSupported();
    s.quickAddKey = m_quickKey;
    s.paletteKey = m_paletteKey;
    s.syncFolder = m_sync ? m_sync->folder() : QString();
    s.syncStatus = syncStatusText();
    if (m_checker && m_checker->isBusy())
        s.linkStatus = QString("در حال بررسی... %1 لینک مونده").arg(m_checker->pending());
    {
        const QSettings st;
        s.webdavUrl = st.value("webdavUrl").toString();
        s.webdavUser = st.value("webdavUser").toString();
        s.webdavPass = st.value("webdavPass").toString();
        s.aiApiKey = st.value("aiApiKey").toString();
        s.aiApiBase = st.value("aiApiBase").toString();
        s.aiApiModel = st.value("aiApiModel").toString();
    }
    for (const auto& b : m_items) {
        if (b.trashedAt > 0) continue;
        ++s.total;
        if (b.pinned) ++s.pinned;
    }
    return s;
}

// ============================== collections ==============================

int MainWindow::collectionIndex(const QString& id) const {
    if (id.isEmpty()) return -1;
    for (int i = 0; i < m_collections.size(); ++i)
        if (m_collections[i].id == id) return i;
    return -1;
}

QColor MainWindow::collectionColor(const QString& id) const {
    const int ci = collectionIndex(id);
    if (ci < 0) return {};
    const QColor fixed(m_collections[ci].color);
    if (!m_collections[ci].color.isEmpty() && fixed.isValid()) return fixed;
    // automatic: brand color of the oldest site in it
    const Bookmark* first = nullptr;
    for (const auto& b : m_items)
        if (b.collection == id && (!first || b.created < first->created)) first = &b;
    if (first)
        if (auto* c = m_cards.value(first->id)) if (c->accent().isValid()) return c->accent();
    return QColor::fromHsl(int(qHash(id) % 360), 150, 135);
}

QString MainWindow::collectionLabel(const QString& id) const {
    const int ci = collectionIndex(id);
    if (ci < 0) return {};
    return (m_collections[ci].emoji + " " + m_collections[ci].name).trimmed();
}

void MainWindow::refreshCollections() {
    if (!m_colBar) return;
    QHash<QString, int> counts;
    int activeTotal = 0;
    for (const auto& b : std::as_const(m_items)) {
        if (b.trashedAt > 0) continue;
        ++activeTotal;
        if (!b.collection.isEmpty()) counts[b.collection]++;
    }
    QList<CollectionBar::Chip> chips;
    chips << CollectionBar::Chip{QString(), QString("🗂  همه"), QColor(), activeTotal};
    for (const auto& c : std::as_const(m_collections)) {
        int n = counts.value(c.id);
        QString label = (c.emoji + "  " + c.name).trimmed();
        if (!c.smartRule.isEmpty()) {            // smart: membership computed from the rule
            n = 0;
            for (const auto& b : std::as_const(m_items))
                if (!b.trashedAt && matchesSmartRule(b, c.smartRule)) ++n;
            label += QStringLiteral(" ✨");
        }
        chips << CollectionBar::Chip{c.id, label, collectionColor(c.id), n};
    }
    m_colBar->setChips(chips);
    m_colBar->setCurrent(m_collectionFilter, false);
}

void MainWindow::newCollection(const QString& assignBookmark) {
    if (!isVisible()) bringToFront();
    CollectionDialog d(this, "کالکشن جدید");
    if (d.exec() != QDialog::Accepted) return;
    Collection c;
    c.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    c.name = d.name();
    c.emoji = d.emoji();
    c.smartRule = d.smartRule();
    c.created = c.modified = nowSecs();
    m_collections << c;
    if (!assignBookmark.isEmpty() && indexOf(assignBookmark) >= 0) {
        moveToCollection(assignBookmark, c.id);
    } else {
        persist();
        refreshCollections();
        showToast(QString("✓  کالکشن «%1» ساخته شد. کارت‌ها رو بکش روش").arg(c.name), 3200);
    }
}

void MainWindow::editCollection(const QString& id) {
    const int ci = collectionIndex(id);
    if (ci < 0) return;
    CollectionDialog d(this, "ویرایش کالکشن", m_collections[ci].name, m_collections[ci].emoji,
                       m_collections[ci].smartRule);
    if (d.exec() != QDialog::Accepted) return;
    const int cj = collectionIndex(id);
    if (cj < 0) return;
    m_collections[cj].name = d.name();
    m_collections[cj].emoji = d.emoji();
    m_collections[cj].smartRule = d.smartRule();
    if (!m_collections[cj].smartRule.isEmpty())
        for (auto& b : m_items)                   // membership is computed now, drop manual links
            if (b.collection == id) b.collection.clear();
    m_collections[cj].modified = nowSecs();
    persist();
    refreshCollections();
    refresh(false);
}

void MainWindow::deleteCollection(const QString& id) {
    const int ci = collectionIndex(id);
    if (ci < 0) return;
    const QString name = m_collections[ci].name;
    const auto answer = QMessageBox::question(this, "حذف کالکشن",
        QString("کالکشن «%1» حذف بشه؟\nلینک‌های داخلش پاک نمیشن، فقط بدون کالکشن میشن.").arg(name));
    if (answer != QMessageBox::Yes) return;
    const int cj = collectionIndex(id);
    if (cj < 0) return;
    for (auto& b : m_items) if (b.collection == id) b.collection.clear();
    m_collections.removeAt(cj);
    m_deleted.insert("col:" + id, nowSecs());
    if (m_collectionFilter == id) {
        m_collectionFilter.clear();
        QSettings().remove("collectionFilter");
    }
    persist();
    refreshCollections();
    refresh(true);
    showToast(QString("کالکشن «%1» حذف شد").arg(name));
}

void MainWindow::moveToCollection(const QString& bookmarkId, const QString& collectionId) {
    if (!collectionId.isEmpty() && isSmartCollection(collectionId)) {
        showToast("این کالکشن هوشمنده؛ عضویتش خودکار با قانونش تعیین می‌شه", 3200);
        return;
    }
    const int i = indexOf(bookmarkId);
    if (i < 0) return;
    const QString target = collectionIndex(collectionId) >= 0 ? collectionId : QString();
    if (m_items[i].collection == target) return;
    m_items[i].collection = target;
    persist();
    refreshCollections();
    refresh(true);
    if (target.isEmpty()) showToast(QString("«%1» از کالکشن بیرون اومد").arg(m_items[i].name));
    else showToast(QString("📁  «%1» رفت توی %2").arg(m_items[i].name, collectionLabel(target)));
}

void MainWindow::showCollectionMenu(const QString& id, const QPoint& globalPos) {
    const int ci = collectionIndex(id);
    if (ci < 0) return;
    QMenu m(this);
    QAction* edit = m.addAction("✏️  تغییر اسم و آیکن");
    QMenu* colors = m.addMenu("🎨  رنگ");
    QAction* autoColor = colors->addAction("✨  خودکار (رنگ سایت‌ها)");
    autoColor->setCheckable(true);
    autoColor->setChecked(m_collections[ci].color.isEmpty());
    const QList<QPair<QString, QString>> presets = {
        {"#6C5CE7", "بنفش"}, {"#3B82F6", "آبی"}, {"#14B8A6", "فیروزه‌ای"}, {"#22C55E", "سبز"},
        {"#F59E0B", "زرد"}, {"#F97316", "نارنجی"}, {"#EF4444", "قرمز"}, {"#EC4899", "صورتی"}};
    QList<QAction*> colorActs;
    for (const auto& pr : presets) {
        QPixmap dot(16, 16);
        dot.fill(Qt::transparent);
        { QPainter dp(&dot); dp.setRenderHint(QPainter::Antialiasing); dp.setPen(Qt::NoPen);
          dp.setBrush(QColor(pr.first)); dp.drawEllipse(2, 2, 12, 12); }
        QAction* a = colors->addAction(QIcon(dot), pr.second);
        a->setData(pr.first);
        a->setCheckable(true);
        a->setChecked(m_collections[ci].color.compare(pr.first, Qt::CaseInsensitive) == 0);
        colorActs << a;
    }
    m.addSeparator();
    QAction* del = m.addAction("🗑  حذف کالکشن");
    QAction* act = m.exec(globalPos);
    if (!act) return;
    if (act == edit) { editCollection(id); return; }
    if (act == del) { deleteCollection(id); return; }
    const int cj = collectionIndex(id);
    if (cj < 0) return;
    if (act == autoColor) m_collections[cj].color.clear();
    else if (colorActs.contains(act)) m_collections[cj].color = act->data().toString();
    else return;
    m_collections[cj].modified = nowSecs();
    persist();
    refreshCollections();
    refresh(false);
}

// extra items in every card's context menu
void MainWindow::extendCardMenu(QMenu& menu, const QString& id) {
    const int i = indexOf(id);
    if (i < 0) return;
    const Bookmark& b = m_items[i];

    // ---- move to collection ----
    QMenu* mv = menu.addMenu("📁  انتقال به کالکشن");
    QAction* none = mv->addAction("بدون کالکشن");
    none->setCheckable(true);
    none->setChecked(b.collection.isEmpty());
    connect(none, &QAction::triggered, this, [this, id] { later(this, [this, id] { moveToCollection(id, {}); }); });
    if (!m_collections.isEmpty()) mv->addSeparator();
    for (const auto& c : std::as_const(m_collections)) {
        QAction* a = mv->addAction((c.emoji + "  " + c.name).trimmed());
        a->setCheckable(true);
        a->setChecked(b.collection == c.id);
        const QString cid = c.id;
        connect(a, &QAction::triggered, this, [this, id, cid] { later(this, [this, id, cid] { moveToCollection(id, cid); }); });
    }
    mv->addSeparator();
    QAction* fresh = mv->addAction("+  کالکشن جدید...");
    connect(fresh, &QAction::triggered, this, [this, id] { later(this, [this, id] { newCollection(id); }); });

    // ---- read later ----
    QMenu* rm = menu.addMenu(b.remindAt > 0 ? "⏰  یادآوری (تنظیم شده)" : "⏰  بعداً بخون (یادآوری)");
    const QDateTime now = QDateTime::currentDateTime();
    auto addWhen = [&](const QString& text, const QDateTime& when) {
        QAction* a = rm->addAction(text);
        const qint64 t = when.toSecsSinceEpoch();
        connect(a, &QAction::triggered, this, [this, id, t] { later(this, [this, id, t] { setReminder(id, t); }); });
    };
    addWhen("یک ساعت دیگه", now.addSecs(3600));
    if (now.time().hour() < 19) addWhen("امشب ساعت ۲۰", QDateTime(now.date(), QTime(20, 0)));
    addWhen("فردا ساعت ۹ صبح", QDateTime(now.date().addDays(1), QTime(9, 0)));
    addWhen("آخر هفته (جمعه ساعت ۱۰)", QDateTime(now.date().addDays((5 - now.date().dayOfWeek() + 7) % 7 == 0 ? 7
                                         : (5 - now.date().dayOfWeek() + 7) % 7), QTime(10, 0)));
    QAction* custom = rm->addAction("زمان دلخواه...");
    connect(custom, &QAction::triggered, this, [this, id] {
        later(this, [this, id] {
            ReminderDialog d(this, QDateTime::currentDateTime().addSecs(2 * 3600));
            if (d.exec() == QDialog::Accepted) setReminder(id, d.dateTime().toSecsSinceEpoch());
        });
    });
    if (b.remindAt > 0) {
        rm->addSeparator();
        QAction* cancel = rm->addAction("✕  لغو یادآوری");
        connect(cancel, &QAction::triggered, this, [this, id] { later(this, [this, id] { setReminder(id, 0); }); });
    }

    // ---- link health ----
    if (b.health == HealthRedirect && !b.redirectTo.isEmpty()) {
        QAction* fix = menu.addAction("↪  به‌روزرسانی آدرس به مقصد جدید");
        fix->setToolTip(b.redirectTo);
        connect(fix, &QAction::triggered, this, [this, id] {
            later(this, [this, id] {
                const int j = indexOf(id);
                if (j < 0) return;
                m_items[j].url = m_items[j].redirectTo;
                m_items[j].redirectTo.clear();
                m_items[j].health = HealthOk;
                persist();
                if (auto* c = m_cards.value(id)) c->setBookmark(m_items[j]);
                refresh(true);
                startFetch(id);
                showToast("✓  آدرس به‌روز شد");
            });
        });
    }
    if (b.health == HealthBroken || b.health == HealthRedirect) {
        QAction* ignore = menu.addAction("✓  این هشدار رو نادیده بگیر");
        connect(ignore, &QAction::triggered, this, [this, id] {
            later(this, [this, id] {
                const int j = indexOf(id);
                if (j < 0) return;
                m_items[j].health = HealthOk;
                m_items[j].redirectTo.clear();
                m_items[j].checkedAt = nowSecs() + 30LL * 86400;     // don't nag again for a month
                persist();
                if (auto* c = m_cards.value(id)) c->setBookmark(m_items[j]);
                refresh(true);
            });
        });
    }
    QAction* aiAct = menu.addAction("🤖  خلاصه و تگ با AI");
    aiAct->setToolTip("با کلید API خودت (تنظیمات ← هوش مصنوعی) خلاصه می‌گیرم و تگ پیشنهاد می‌دم");
    connect(aiAct, &QAction::triggered, this, [this, id] { later(this, [this, id] { aiSummarize(id); }); });

    QAction* checkOne = menu.addAction("🔍  بررسی سلامت این لینک");
    connect(checkOne, &QAction::triggered, this, [this, id] {
        later(this, [this, id] {
            const int j = indexOf(id);
            if (j < 0) return;
            m_checkManual = true;
            m_checkFound = 0;
            m_checker->enqueue(id, QUrl(m_items[j].url));
        });
    });
}

// ============================== link health ==============================

void MainWindow::checkLinks(bool force) {
    if (!force && !m_linkCheck) return;
    const qint64 now = nowSecs();
    if (!m_checker->isBusy()) m_checkFound = 0;
    int n = 0;
    for (const auto& b : std::as_const(m_items)) {
        if (force || now - b.checkedAt > 86400) { m_checker->enqueue(b.id, QUrl(b.url)); ++n; }
    }
    if (n == 0) { if (force) showToast("لینکی برای بررسی نیست"); return; }
    if (force) {
        m_checkManual = true;
        showToast(QString("🔍  در حال بررسی %1 لینک...").arg(n), 2500);
        m_settings->setLinkStatus(QString("در حال بررسی %1 لینک...").arg(n));
    }
}

void MainWindow::onLinkChecked(const QString& id, int health, const QString& redirect) {
    const int i = indexOf(id);
    if (i < 0) return;
    Bookmark& b = m_items[i];
    b.checkedAt = nowSecs();
    if (health != HealthUnknown) {                       // inconclusive results keep the old verdict
        b.health = health;
        b.redirectTo = health == HealthRedirect ? redirect : QString();
    }
    if (b.health == HealthBroken || b.health == HealthRedirect) ++m_checkFound;
    if (auto* c = m_cards.value(id)) c->setBookmark(b);
    if (m_checker->pending() % 10 == 0 && m_checker->isBusy())
        m_settings->setLinkStatus(QString("در حال بررسی... %1 لینک مونده").arg(m_checker->pending()));
}

// ============================== reminders ==============================

void MainWindow::setReminder(const QString& id, qint64 when) {
    const int i = indexOf(id);
    if (i < 0) return;
    m_items[i].remindAt = when;
    persist();
    if (auto* c = m_cards.value(id)) c->setBookmark(m_items[i]);
    if (when > 0)
        showToast(QString("⏰  یادآوری برای %1 تنظیم شد")
                  .arg(QDateTime::fromSecsSinceEpoch(when).toString("yyyy/MM/dd  HH:mm")), 3000);
    else
        showToast("یادآوری لغو شد");
}

void MainWindow::checkReminders() {
    const qint64 now = nowSecs();
    bool changed = false;
    for (auto& b : m_items) {
        if (b.remindAt <= 0 || b.remindAt > now) continue;
        b.remindAt = 0;
        changed = true;
        m_lastNotified = b.id;
        QString host = QUrl(b.url).host();
        if (host.startsWith("www.")) host = host.mid(4);
        if (m_tray && m_tray->isVisible() && QSystemTrayIcon::supportsMessages()) {
            m_tray->showMessage("⏰  وقت خوندنه!", b.name + "\n" + host + "\n(برای باز کردن کلیک کن)",
                                QSystemTrayIcon::Information, 12000);
        } else {
            bringToFront();
            showToast(QString("⏰  یادآوری: %1").arg(b.name), 6000);
        }
        if (auto* c = m_cards.value(b.id)) c->setBookmark(b);
    }
    if (changed) persist();
}

// ============================== tray & quitting ==============================

void MainWindow::setupTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) return;
    m_tray = new QSystemTrayIcon(QIcon(":/icon.png"), this);
    m_tray->setToolTip("LinkVault");
    m_trayMenu = new QMenu(this);
    m_trayMenu->addAction("🔖  باز کردن LinkVault", this, [this] { bringToFront(); });
    m_trayMenu->addAction("⚡  افزودن سریع", this, [this] { showQuickAdd(); });
    m_trayMenu->addAction("🔍  جستجوی سریع", this, [this] { showPalette(); });
    m_trayMenu->addAction("🔄  بررسی به‌روزرسانی", this, [this] { checkForUpdates(true); });
    m_trayMenu->addSeparator();
    m_trayMenu->addAction("⏻  خروج", this, [this] { quitApp(); });
    m_tray->setContextMenu(m_trayMenu);
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick) bringToFront();
    });
    connect(m_tray, &QSystemTrayIcon::messageClicked, this, [this] {
        if (m_updatePromptPending) {           // update balloon was clicked: prompt now
            m_updatePromptPending = false;
            bringToFront();
            promptUpdate();
            return;
        }
        if (!m_lastNotified.isEmpty() && indexOf(m_lastNotified) >= 0) onOpen(m_lastNotified);
    });
    m_tray->show();
}

void MainWindow::quitApp() {
    if (m_quitting && !isVisible()) { qApp->quit(); return; }
    m_quitting = true;
    commitPendingDelete();
    if (isVisible()) QSettings().setValue("geometry", saveGeometry());
    if (m_sync && m_sync->enabled()) m_sync->writeNow();
    if (m_tray) m_tray->hide();
    QTimer::singleShot(0, qApp, &QCoreApplication::quit);
}

// ============================== hotkeys, quick add, palette ==============================

void MainWindow::applyHotkeys(bool report) {
    if (!GlobalHotkeys::isSupported()) return;
    const bool okQ = m_hotkeys->setHotkey(GlobalHotkeys::QuickAdd, m_quickKey);
    const bool okP = m_hotkeys->setHotkey(GlobalHotkeys::Palette, m_paletteKey);
    const QString err = "این میانبر آزاد نیست (یا یه برنامه‌ی دیگه گرفتتش). یه ترکیب دیگه با Ctrl/Alt امتحان کن";
    m_settings->setHotkeyError(1, okQ ? QString() : err);
    m_settings->setHotkeyError(2, okP ? QString() : err);
    if (report && okQ && okP) showToast("✓  میانبر ثبت شد");
}

void MainWindow::showQuickAdd() {
    if (m_palette->isVisible()) m_palette->dismiss();
    QString clip = QApplication::clipboard()->text().trimmed();
    if (!(clip.startsWith("http") || clip.startsWith("www.")) || clip.contains('\n') || clip.size() > 2000) clip.clear();
    QList<QPair<QString, QString>> cols{{QString(), QString("📂  بدون کالکشن")}};
    for (const auto& c : std::as_const(m_collections)) cols << qMakePair(c.id, (c.emoji + "  " + c.name).trimmed());
    m_quickAdd->open(clip, cols, m_collectionFilter);
}

void MainWindow::showPalette() {
    if (m_quickAdd->isVisible()) m_quickAdd->dismiss();
    if (m_palette->isVisible() && !m_palette->isClosing()) { m_palette->dismiss(); return; }   // toggle
    m_palette->open();
}

QList<PaletteItem> MainWindow::paletteQuery(const QString& text) {
    QList<PaletteItem> out;
    if (text.startsWith('>')) {
        struct Cmd { const char* key; const char* glyph; const char* title; const char* sub; };
        static const Cmd cmds[] = {
            {"add", "+", "افزودن سایت", "Ctrl+N"},
            {"quick", "⚡", "افزودن سریع از کلیپ‌بورد", ""},
            {"collection", "📁", "کالکشن جدید", ""},
            {"settings", "⚙", "تنظیمات", "Ctrl+,"},
            {"light", "☀️", "تم روز", ""},
            {"dark", "🌙", "تم شب", ""},
            {"system", "💻", "تم هماهنگ با سیستم", ""},
            {"mica", "🪟", "روشن / خاموش کردن پس‌زمینه‌ی شیشه‌ای", ""},
            {"nextaccent", "🎨", "رنگ تأکیدی بعدی", ""},
            {"nextshell", "🖼", "پوستهٔ پس‌زمینهٔ بعدی", ""},
            {"check", "🔍", "بررسی سلامت همه‌ی لینک‌ها", ""},
            {"problems", "⚠️", "نمایش لینک‌های مشکل‌دار", ""},
            {"sync", "☁️", "سینک الان", ""},
            {"update", "🔄", "بررسی به‌روزرسانی", ""},
            {"export", "⬆", "خروجی گرفتن (پشتیبان)", ""},
            {"folder", "📂", "باز کردن پوشه‌ی داده‌ها", ""},
            {"stats", "📊", "آمار و بینش لینک‌ها", ""},
            {"trash", "🗑", "نمایش زباله‌دان", ""},
            {"emptytrash", "🗑", "خالی کردن زباله‌دان (حذف همیشگی)", ""},
            {"quit", "⏻", "خروج از برنامه", ""},
        };
        const QStringList tokens = normQ(text.mid(1)).simplified().split(' ', Qt::SkipEmptyParts);
        for (const Cmd& c : cmds) {
            const QString title = QString::fromUtf8(c.title);
            const QString hay = normQ(title + " " + QString::fromLatin1(c.key));
            bool ok = true;
            for (const auto& t : tokens) if (!hay.contains(t)) { ok = false; break; }
            if (!ok) continue;
            PaletteItem it;
            it.key = QString::fromLatin1(c.key);
            it.title = title;
            it.subtitle = QString::fromUtf8(c.sub);
            it.glyph = QString::fromUtf8(c.glyph);
            it.command = true;
            out << it;
        }
        return out;
    }

    QStringList tokens;
    for (const auto& w : text.simplified().split(' ', Qt::SkipEmptyParts)) tokens << normQ(w);
    struct Hit { int idx; int score; };
    QList<Hit> hits;
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].trashedAt > 0) continue;
        const int sc = tokens.isEmpty() ? 0 : matchScore(m_items[i], tokens);
        if (sc >= 0) hits << Hit{i, sc};
    }
    std::stable_sort(hits.begin(), hits.end(), [&](const Hit& a, const Hit& b) {
        if (a.score != b.score) return a.score > b.score;
        const Bookmark& x = m_items[a.idx];
        const Bookmark& y = m_items[b.idx];
        if (x.pinned != y.pinned) return x.pinned;                    // empty query: pinned + recent first
        if (x.lastOpened != y.lastOpened) return x.lastOpened > y.lastOpened;
        return x.visits > y.visits;
    });
    // collections that match also show up (jump into them)
    if (!tokens.isEmpty()) {
        for (const auto& c : std::as_const(m_collections)) {
            const QString hay = normQ(c.name);
            bool ok = true;
            for (const auto& t : tokens) if (!hay.contains(t)) { ok = false; break; }
            if (!ok) continue;
            PaletteItem it;
            it.key = "col:" + c.id;
            it.title = (c.emoji + "  " + c.name).trimmed();
            it.subtitle = "رفتن به کالکشن";
            it.glyph = c.emoji.isEmpty() ? QString("📁") : c.emoji;
            it.color = collectionColor(c.id);
            it.command = true;
            out << it;
        }
    }
    for (const Hit& h : hits) {
        if (out.size() >= 8) break;
        const Bookmark& b = m_items[h.idx];
        PaletteItem it;
        it.key = b.id;
        it.title = (b.pinned ? QString("📌 ") : QString()) + b.name;
        QString host = QUrl(b.url).host();
        if (host.startsWith("www.")) host = host.mid(4);
        it.subtitle = b.collection.isEmpty() ? host : host + "   ·   " + collectionLabel(b.collection);
        it.iconPath = b.iconPath;
        it.glyph = b.name.left(1).toUpper();
        if (auto* c = m_cards.value(b.id)) it.color = c->accent();
        out << it;
    }
    return out;
}

void MainWindow::onPaletteActivated(const PaletteItem& item, bool copyOnly) {
    if (!item.command) {
        if (copyOnly) onCopy(item.key); else onOpen(item.key);
        return;
    }
    const QString k = item.key;
    auto front = [this] { bringToFront(); goHome(); };
    if (k.startsWith("col:")) {
        front();
        m_collectionFilter = k.mid(4);
        QSettings().setValue("collectionFilter", m_collectionFilter);
        m_colBar->setCurrent(m_collectionFilter);
        refresh(true);
        smoothScrollTo(0);
    } else if (k == "add") { front(); addBookmark(); }
    else if (k == "quick") { QTimer::singleShot(220, this, [this] { showQuickAdd(); }); }
    else if (k == "collection") { front(); newCollection(); }
    else if (k == "settings") { bringToFront(); openSettings(); }
    else if (k == "light" || k == "dark" || k == "system") {
        m_themeMode = k == "light" ? 0 : k == "dark" ? 1 : 2;
        QSettings().setValue("themeMode", m_themeMode);
        applyTheme(true);
    } else if (k == "mica") {
        if (!micaSupported()) { showToast("پس‌زمینه‌ی شیشه‌ای اینجا در دسترس نیست", 3000); return; }
        m_mica = !m_mica;
        QSettings().setValue("mica", m_mica);
        updateMaterial();
        showToast(m_mica ? "🪟  پس‌زمینه‌ی شیشه‌ای روشن شد" : "پس‌زمینه‌ی شیشه‌ای خاموش شد");
    } else if (k == "nextaccent") {
        int n = 0; const Theme::AccentPreset* presets = Theme::accentPresets(&n);
        m_accent = (m_accent + 1) % n;
        Theme::setAccent(m_accent);
        QSettings().setValue("accent", m_accent);
        applyTheme(true);
        showToast(QString("🎨  رنگ تأکیدی: %1").arg(QString::fromUtf8(presets[m_accent].name)));
    } else if (k == "nextshell") {
        int n = 0; const Theme::BgScheme* schemes = Theme::bgSchemes(&n);
        m_bgScheme = (m_bgScheme + 1) % n;
        Theme::setBgScheme(m_bgScheme);
        QSettings().setValue("bgScheme", m_bgScheme);
        applyTheme(true);
        showToast(QString("🖼  پوسته: %1").arg(QString::fromUtf8(schemes[m_bgScheme].name)));
    } else if (k == "check") { checkLinks(true); }
    else if (k == "problems") {
        front();
        m_filterMode = 2;
        m_filter->setCurrent(2);
        refresh(true);
    } else if (k == "sync") {
        if (m_webdav && m_webdav->configured()) {
            bringToFront();
            m_webdav->pull();
            m_webdavTimer->start();
            showToast("☁️  سینک WebDAV شروع شد", 2500);
            return;
        }
        if (!m_sync->enabled()) { bringToFront(); openSettings(); showToast("اول یه پوشه‌ی سینک انتخاب کن", 3000); return; }
        SyncData remote;
        if (m_sync->readRemote(remote)) mergeRemote(remote);
        m_sync->writeNow();
        showToast("☁️  سینک انجام شد");
    } else if (k == "stats") { showStats(); }
    else if (k == "emptytrash") { emptyTrash(); }
    else if (k == "trash") {
        front();
        m_filterMode = 3;
        m_filter->setCurrent(3);
        refresh(true);
        smoothScrollTo(0);
    } else if (k == "update") { bringToFront(); checkForUpdates(true); }
    else if (k == "export") { bringToFront(); exportData(); }
    else if (k == "folder") { QDesktopServices::openUrl(QUrl::fromLocalFile(Storage::dataDir())); }
    else if (k == "quit") { quitApp(); }
}

// ============================== Mica-style material ==============================

bool MainWindow::micaSupported() const { return !wallpaperPath().isEmpty(); }

void MainWindow::updateMaterial() {
    if (!m_backdrop) return;
    if (!m_mica || !micaSupported()) { m_backdrop->setMaterial({}, {}); return; }
    QScreen* sc = screen() ? screen() : QGuiApplication::primaryScreen();
    if (!sc) return;
    const QRect g = sc->geometry();
    QImage src(wallpaperPath());
    if (src.isNull() || g.isEmpty()) { m_backdrop->setMaterial({}, {}); return; }
    // "fill" the screen like Windows does, then blur by shrinking hard and scaling back up in steps
    QImage fill = src.scaled(g.size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    fill = fill.copy((fill.width() - g.width()) / 2, (fill.height() - g.height()) / 2, g.width(), g.height());
    const QSize tiny(qMax(8, g.width() / 28), qMax(6, g.height() / 28));
    const QImage blurred = fill.scaled(tiny, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                               .scaled(g.size() / 6, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                               .scaled(g.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                               .convertToFormat(QImage::Format_RGB32);
    m_backdrop->setMaterial(blurred, g);
    m_backdrop->setWindowPos(geometry().topLeft());
}

// ============================== sync ==============================

SyncData MainWindow::syncSnapshot() const {
    SyncData d;
    d.items = m_items;
    d.collections = m_collections;
    d.deleted = m_deleted;
    return d;
}

QString MainWindow::syncStatusText() const {
    if (m_webdav && m_webdav->configured()) {
        const QString t = m_webdav->statusText();
        return t.isEmpty() ? QString("WebDAV: در حال اتصال...") : t;
    }
    if (!m_sync || !m_sync->enabled()) return {};
    if (m_sync->lastSync() <= 0) return "هنوز سینک نشده";
    return QString("آخرین سینک: %1").arg(QDateTime::fromSecsSinceEpoch(m_sync->lastSync()).toString("HH:mm:ss"));
}

void MainWindow::chooseSyncFolder() {
    QString start = qEnvironmentVariable("OneDrive");
    if (start.isEmpty()) start = QDir::homePath();
    const QString dir = QFileDialog::getExistingDirectory(this, "انتخاب پوشه‌ی سینک (مثلاً داخل OneDrive)", start);
    if (dir.isEmpty()) return;
    // use a LinkVault sub-folder unless the chosen folder already is one
    QString folder = dir;
    if (!QFile::exists(dir + "/LinkVault-sync.json") && QFileInfo(dir).fileName() != "LinkVault") folder = dir + "/LinkVault";
    if (!QDir().mkpath(folder)) { showToast("ساختن پوشه انجام نشد", 3000); return; }
    m_sync->setFolder(folder);
    QSettings().setValue("syncFolder", folder);
    SyncData remote;
    const bool hadRemote = m_sync->readRemote(remote);
    if (hadRemote) mergeRemote(remote);
    m_sync->writeNow();
    showToast(hadRemote ? "☁️  سینک روشن شد و لینک‌های اون دستگاه هم اومدن" : "☁️  سینک روشن شد", 3200);
}


// ============================== v3.2: smart features ==============================

void MainWindow::handleExternalAdd(const QString& url, const QString& title, const QString& collectionName) {
    bringToFront();
    const QString clean = url.trimmed();
    if (clean.isEmpty()) { showToast("لینک خالی رسید", 3000); return; }
    const QString normalized = parseUserUrl(clean).toString();
    for (const Bookmark& b : std::as_const(m_items)) {
        if (b.trashedAt > 0) continue;
        if (QUrl(b.url).adjusted(QUrl::StripTrailingSlash) == QUrl(normalized).adjusted(QUrl::StripTrailingSlash)) {
            m_search->setText(b.name);
            goHome();
            refresh(true);
            showToast(QString("«%1» قبلاً ذخیره شده").arg(b.name), 3500);
            return;
        }
    }
    QString colId = suggestedCollection(clean, title);
    if (!collectionName.isEmpty()) {
        for (const Collection& c : std::as_const(m_collections))
            if (c.name.compare(collectionName, Qt::CaseInsensitive) == 0) { colId = c.id; break; }
    }
    if (m_palette && m_palette->isVisible()) m_palette->dismiss();
    QList<QPair<QString, QString>> cols{{QString(), QString("📂  بدون کالکشن")}};
    for (const auto& c : std::as_const(m_collections))
        cols << qMakePair(c.id, (c.emoji + "  " + c.name).trimmed());
    m_quickAdd->open(normalized, cols, colId, title.trimmed());
}

void MainWindow::showStats() {
    bringToFront();
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    int active = 0, pinned = 0, tagged = 0, noted = 0, archived = 0, broken = 0, trashed = 0, stale = 0;
    QHash<QString, int> domains;
    QList<const Bookmark*> visited, staleItems;
    for (const Bookmark& b : std::as_const(m_items)) {
        if (b.trashedAt > 0) { ++trashed; continue; }
        ++active;
        if (b.pinned) ++pinned;
        if (!b.tags.isEmpty()) ++tagged;
        if (!b.note.isEmpty()) ++noted;
        if (!b.archivePath.isEmpty()) ++archived;
        if (b.health == HealthBroken || b.health == HealthRedirect) ++broken;
        QString host = QUrl(b.url).host();
        if (host.startsWith("www.")) host = host.mid(4);
        domains[host]++;
        if (b.visits > 0) visited << &b;
        const qint64 ref = b.lastOpened > 0 ? b.lastOpened : b.created;
        if (ref && now - ref >= 180LL * 86400) { ++stale; staleItems << &b; }
    }
    std::stable_sort(visited.begin(), visited.end(), [](const Bookmark* a, const Bookmark* b) { return a->visits > b->visits; });

    QStringList top;
    QList<QPair<QString, int>> domList;
    for (auto it = domains.begin(); it != domains.end(); ++it) domList << qMakePair(it.key(), it.value());
    std::stable_sort(domList.begin(), domList.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    for (int i = 0; i < qMin(5, int(domList.size())); ++i)
        top << QString("  %1. %2 — %3 لینک").arg(i + 1).arg(domList[i].first).arg(domList[i].second);

    QStringList topVisited;
    for (int i = 0; i < qMin(5, int(visited.size())); ++i)
        topVisited << QString("  %1. %2 (%3 بار)").arg(i + 1).arg(visited[i]->name.left(42)).arg(visited[i]->visits);

    QString text;
    text += QString("📊  آمار لینک‌ها\n\n");
    text += QString("کل لینک‌های فعال: %1   (📌 سنجاق‌شده: %2   🗑 در زباله‌دان: %3)\n").arg(active).arg(pinned).arg(trashed);
    text += QString("با تگ: %1   •   با یادداشت: %2   •   نسخهٔ آفلاین: %3\n").arg(tagged).arg(noted).arg(archived);
    text += QString("⚠️ مشکل‌دار (خراب یا ریدایرکت): %1\n\n").arg(broken);
    if (!top.isEmpty()) text += "پرداوم‌ترین دامنه‌ها:\n" + top.join("\n") + "\n\n";
    if (!topVisited.isEmpty()) text += "پربازدیدترین‌ها:\n" + topVisited.join("\n") + "\n\n";
    text += QString("لینک‌های قدیمی و بلااستفاده (بیش از ۶ ماه باز نشده‌اند): %1 تا\n").arg(stale);
    text += "با «نمایش قدیمی‌ها» می‌تونی یک‌جا ببینیشون و پاکشون کنی (می‌رن زباله‌دان و قابل برگشتنن).";

    QMessageBox box(this);
    box.setWindowTitle("آمار و بینش");
    box.setText(text);
    box.setIcon(QMessageBox::Information);
    QPushButton* showStale = box.addButton("نمایش قدیمی‌ها", QMessageBox::ActionRole);
    box.addButton("بستن", QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() == showStale) {
        goHome();
        m_filterMode = 0;
        if (m_filter) m_filter->setCurrent(0);
        m_search->setText(QStringLiteral("is:stale"));
        refresh(true);
        smoothScrollTo(0);
    }
}

void MainWindow::showSimilar(const QString& id) {
    const int self = indexOf(id);
    if (self < 0) return;
    const Bookmark& me = m_items[self];
    auto hostOf = [](const QString& u) {
        QString h = QUrl(u).host();
        if (h.startsWith("www.")) h = h.mid(4);
        return h.toLower();
    };
    const QString myHost = hostOf(me.url);
    QSet<QString> myWords;
    for (const QString& w : normQ(me.name).split(QLatin1Char(' '))) myWords.insert(w);
    struct Cand { int idx; int score; };
    QList<Cand> cands;
    for (int i = 0; i < m_items.size(); ++i) {
        if (i == self) continue;
        const Bookmark& b = m_items[i];
        if (b.trashedAt > 0) continue;
        int score = 0;
        if (hostOf(b.url) == myHost && !myHost.isEmpty()) score += 2;
        QSet<QString> words;
        for (const QString& w : normQ(b.name).split(QLatin1Char(' '))) words.insert(w);
        int shared = 0;
        for (const QString& w : words)
            if (w.size() > 2 && myWords.contains(w)) ++shared;
        score += shared * 2;
        if (score >= 3) cands << Cand{i, score};
    }
    if (cands.isEmpty()) {
        showToast("لینک مشابهی پیدا نشد", 2800);
        return;
    }
    std::stable_sort(cands.begin(), cands.end(), [&](const Cand& a, const Cand& b) {
        if (a.score != b.score) return a.score > b.score;
        return m_items[a.idx].created > m_items[b.idx].created;
    });
    if (cands.size() > 15) cands.resize(15);

    QStringList lines;
    for (const Cand& c : cands) {
        const Bookmark& b = m_items[c.idx];
        lines << QString("•  %1\n   %2").arg(b.name.left(60), b.url.left(90));
    }
    const QString text = QString("لینک‌های مشابه یا هم‌دامنه با «%1»:\n\n%2")
                             .arg(me.name.left(50), lines.join("\n"));
    QMessageBox box(this);
    box.setWindowTitle("لینک‌های مشابه");
    box.setText(text);
    box.setIcon(QMessageBox::Information);
    QPushButton* trashBtn = box.addButton("همه به زباله‌دان (به‌جز سنجاق‌شده‌ها)", QMessageBox::ActionRole);
    box.addButton("بستن", QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() != trashBtn) return;

    const qint64 now = QDateTime::currentSecsSinceEpoch();
    int n = 0;
    for (const Cand& c : cands) {
        Bookmark& b = m_items[c.idx];
        if (b.pinned || b.trashedAt > 0) continue;
        b.trashedAt = now;
        ++n;
    }
    if (n == 0) { showToast("چیزی برای انتقال نبود", 2500); return; }
    persist();
    refreshCollections();
    refresh(true);
    showToast(QString("%1 لینک مشابه به زباله‌دان رفت (از زباله‌دان قابل برگشتنن)").arg(n), 3500);
}

// In-app self-update (v3.3): swap the extracted portable build over the
// running program's files. A running .exe and its loaded DLLs cannot be
// overwritten on Windows, but they CAN be renamed -- so every target file is
// first renamed to "<name>.lvold" (startup deletes those) and then replaced
// with the new copy. The .exe goes last; any failure rolls everything back.
bool MainWindow::applyPortableUpdate(const QString& extractedDir, QString& error) {
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!QFile::exists(extractedDir + QStringLiteral("/LinkVault.exe"))) {
        error = QStringLiteral("فایل LinkVault.exe در بستهٔ به‌روزرسانی پیدا نشد");
        return false;
    }
    {   // the install folder must be writable (portable + per-user installs are).
        // Program Files (all-users) installs fail here; the caller then falls
        // back to a silent Setup install instead of showing an error.
        QFile probe(appDir + QStringLiteral("/.lv-write-test"));
        if (!probe.open(QIODevice::WriteOnly)) {
            error = QStringLiteral("پوشهٔ برنامه قابل‌نوشتن نیست (نصب سیستمی)");
            return false;
        }
        probe.close();
        QFile::remove(probe.fileName());
    }
    auto fileHash = [](const QString& path) -> QByteArray {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return {};
        QCryptographicHash h(QCryptographicHash::Sha1);
        if (!h.addData(&f)) return {};
        return h.result();
    };
    QStringList rels;
    QDirIterator it(extractedDir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    const QDir root(extractedDir);
    while (it.hasNext()) rels << root.relativeFilePath(it.next());
    // program files last: if anything fails earlier we roll back cleanly
    std::stable_sort(rels.begin(), rels.end(), [](const QString& a, const QString& b) {
        const bool aExe = a.compare(QStringLiteral("LinkVault.exe"), Qt::CaseInsensitive) == 0;
        const bool bExe = b.compare(QStringLiteral("LinkVault.exe"), Qt::CaseInsensitive) == 0;
        return aExe == bExe ? (a < b) : !aExe;
    });

    struct Swapped { QString dest; QString backup; bool backedUp = false; };
    QList<Swapped> done;
    auto rollback = [&done] {
        for (int i = done.size() - 1; i >= 0; --i) {
            QFile::remove(done[i].dest);
            if (done[i].backedUp) QFile::rename(done[i].backup, done[i].dest);
        }
        done.clear();
    };
    // antivirus and similar tools briefly lock brand-new files; retry a few times
    auto tryRename = [](const QString& from, const QString& to) -> bool {
        for (int i = 0; i < 3; ++i) {
            if (QFile::rename(from, to)) return true;
            QThread::msleep(150);
        }
        return false;
    };
    auto tryCopy = [](const QString& src, const QString& dest) -> bool {
        for (int i = 0; i < 3; ++i) {
            QFile::remove(dest);
            if (QFile::copy(src, dest)) return true;
            QThread::msleep(150);
        }
        return false;
    };

    const QString bakSuffix = QStringLiteral(".lvold");
    for (const QString& rel : rels) {
        const QString src = extractedDir + "/" + rel;
        const QString dest = appDir + "/" + rel;
        QDir().mkpath(QFileInfo(dest).absolutePath());
        if (QFile::exists(dest) && QFileInfo(dest).size() == QFileInfo(src).size()) {
            const QByteArray a = fileHash(dest), b = fileHash(src);
            if (!a.isEmpty() && a == b) continue;         // unchanged (most DLLs): leave it alone
        }
        Swapped sw;
        sw.dest = dest;
        sw.backup = dest + bakSuffix;
        if (QFile::exists(dest)) {
            QFile::remove(sw.backup);
            if (!tryRename(dest, sw.backup)) {
                rollback();
                error = QStringLiteral("جایگزینی فایل «%1» انجام نشد؛ برنامه دست نخورده موند").arg(rel);
                return false;
            }
            sw.backedUp = true;
        }
        done << sw;                                       // tracked BEFORE the copy so a
        if (!tryCopy(src, dest)) {                        // partial copy also rolls back
            rollback();
            error = QStringLiteral("کپی فایل «%1» ناموفق بود؛ برنامه دست نخورده موند").arg(rel);
            return false;
        }
    }
    return true;
}

// ---- shared AI plumbing (settings test / model list / summarize) ----

QString MainWindow::aiErrorText(int httpCode, QNetworkReply* reply) const {
    QString serverMsg;
    if (reply) {
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        serverMsg = doc.object()["error"].toObject()["message"].toString().trimmed();
    }
    QString base;
    switch (httpCode) {
    case 0:   base = QStringLiteral("به API وصل نشد (اینترنت یا آدرس پایه رو چک کن)"); break;
    case 400: base = QStringLiteral("درخواست رد شد (HTTP 400) — مدل یا پارامترها رو چک کن"); break;
    case 401:
    case 403: base = QStringLiteral("کلید API قبول نشد (HTTP %1)").arg(httpCode); break;
    case 404: base = QStringLiteral("مدل یا آدرس پایه پیدا نشد (HTTP 404)"); break;
    case 429: base = QStringLiteral("محدودیت نرخ درخواست (HTTP 429) — کمی بعد دوباره تلاش کن"); break;
    default:  base = QStringLiteral("خطای API (HTTP %1)").arg(httpCode); break;
    }
    if (!serverMsg.isEmpty()) base += QStringLiteral(" — ") + serverMsg.left(140);
    return base;
}

namespace {
struct AiConf { QString key, base, model; bool localNoKey = false; };
AiConf readAiConf() {
    const QSettings st;
    AiConf c;
    c.key = st.value("aiApiKey").toString().trimmed();
    c.base = st.value("aiApiBase", QStringLiteral("https://api.openai.com/v1")).toString().trimmed();
    if (c.base.isEmpty()) c.base = QStringLiteral("https://api.openai.com/v1");
    while (c.base.endsWith(QLatin1Char('/'))) c.base.chop(1);
    c.model = st.value("aiApiModel", QStringLiteral("gpt-4o-mini")).toString().trimmed();
    if (c.model.isEmpty()) c.model = QStringLiteral("gpt-4o-mini");
    c.localNoKey = c.key.isEmpty()
        && (c.base.contains(QStringLiteral("localhost")) || c.base.contains(QStringLiteral("127.0.0.1")));
    return c;
}
QNetworkRequest aiAuthRequest(QNetworkAccessManager* nam, const QUrl& url, const QString& key) {
    Q_UNUSED(nam);
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    if (!key.isEmpty()) req.setRawHeader("Authorization", "Bearer " + key.toUtf8());
    req.setTransferTimeout(30000);
    return req;
}
} // namespace

void MainWindow::aiTestConnection() {
    const AiConf c = readAiConf();
    if (c.key.isEmpty() && !c.localNoKey) {
        m_settings->setAiStatus(QStringLiteral("اول کلید API رو وارد کن"), true);
        return;
    }
    m_settings->setAiStatus(QStringLiteral("در حال تست اتصال..."));
    if (!m_aiNam) m_aiNam = new QNetworkAccessManager(this);
    const QJsonObject payload{
        {"model", c.model},
        {"max_tokens", 1},
        {"messages", QJsonArray{QJsonObject{{"role", "user"}, {"content", "ping"}}}},
    };
    auto* reply = m_aiNam->post(aiAuthRequest(m_aiNam, QUrl(c.base + "/chat/completions"), c.key),
                                QJsonDocument(payload).toJson());
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError) {
            m_settings->setAiStatus(QStringLiteral("❌ ") + aiErrorText(code, reply), true);
            return;
        }
        m_settings->setAiStatus(QStringLiteral("✅ اتصال برقراره — مدل «%1» پاسخ داد").arg(readAiConf().model));
    });
}

void MainWindow::aiFetchModels() {
    const AiConf c = readAiConf();
    if (c.key.isEmpty() && !c.localNoKey) {
        m_settings->setAiStatus(QStringLiteral("اول کلید API رو وارد کن"), true);
        return;
    }
    m_settings->setAiStatus(QStringLiteral("در حال گرفتن لیست مدل‌ها..."));
    if (!m_aiNam) m_aiNam = new QNetworkAccessManager(this);
    auto* reply = m_aiNam->get(aiAuthRequest(m_aiNam, QUrl(c.base + "/models"), c.key));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError) {
            m_settings->setAiStatus(QStringLiteral("❌ ") + aiErrorText(code, reply), true);
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        QStringList models;
        for (const auto& v : doc.object()["data"].toArray()) {
            const QString id = v.toObject()["id"].toString().trimmed();
            if (!id.isEmpty()) models << id;
        }
        std::sort(models.begin(), models.end());
        if (models.isEmpty()) {
            m_settings->setAiStatus(QStringLiteral("مدلی از API برنگشت"), true);
            return;
        }
        m_settings->setAiModels(models);
        m_settings->setAiStatus(QStringLiteral("✅ %1 مدل پیدا شد — از لیست انتخاب کن").arg(models.size()));
    });
}

void MainWindow::openInternalBrowser(const QString& url) {
    if (!m_browser) m_browser = new InternalBrowser(this);
    m_browser->show();
    m_browser->raise();
    m_browser->activateWindow();
    m_browser->openUrl(QUrl(url));
}

void MainWindow::resetSettings() {
    if (QMessageBox::question(this, "بازنشانی تنظیمات",
            "همه‌ی تنظیمات (تم، میانبرها، سینک، کلید AI و...) به پیش‌فرض برمی‌گردن و برنامه ری‌استارت می‌شه.\n"
            "لینک‌ها و کالکشن‌ها دست نمی‌خورن. ادامه بدم؟") != QMessageBox::Yes)
        return;
    QSettings().clear();
    QSettings().sync();
    QStringList args = QCoreApplication::arguments().mid(1);
    args.removeAll(QStringLiteral("--lv-updated"));
    args << QStringLiteral("--lv-updated");           // new instance waits for this one to exit
    if (!isVisible()) args << QStringLiteral("--background");
    QProcess::startDetached(QCoreApplication::applicationDirPath() + QStringLiteral("/LinkVault.exe"),
                            args, QCoreApplication::applicationDirPath());
    quitApp();
}

void MainWindow::aiSummarize(const QString& id) {
    const int i = indexOf(id);
    if (i < 0) return;
    const Bookmark b = m_items[i];
    const AiConf conf = readAiConf();
    const QString& key = conf.key;
    const QString& base = conf.base;
    const QString& model = conf.model;
    if (key.isEmpty() && !conf.localNoKey) {
        showToast("اول کلید API رو توی تنظیمات، بخش «هوش مصنوعی» بذار", 4000);
        return;
    }
    if (m_aiBusy) { showToast("یه درخواست AI الان در حال انجامه...", 2500); return; }

    QString text;
    if (!b.archivePath.isEmpty() && QFile::exists(b.archivePath)) {
        QFile f(b.archivePath);
        if (f.open(QIODevice::ReadOnly)) {
            QString html = QString::fromUtf8(f.readAll());
            html.replace(QRegularExpression("<script[^>]*>.*?</script>", QRegularExpression::DotMatchesEverythingOption), " ");
            html.replace(QRegularExpression("<style[^>]*>.*?</style>", QRegularExpression::DotMatchesEverythingOption), " ");
            html.replace(QRegularExpression("<[^>]*>"), " ");
            text = html.simplified();
        }
    }
    if (text.size() < 200) text = b.name + "\n" + b.url;
    text = text.left(3500);

    const QString system =
        "You are a bookmark assistant. Read the page text and reply with ONLY a JSON object like "
        "{\"summary\":\"2-3 sentence summary in Persian (Farsi)\",\"tags\":[\"tag1\",\"tag2\"]} "
        "with up to 5 short Persian tags. No markdown, no extra text.";
    const QJsonObject payload{
        {"model", model.isEmpty() ? QStringLiteral("gpt-4o-mini") : model},
        {"temperature", 0.3},
        {"messages", QJsonArray{
             QJsonObject{{"role", "system"}, {"content", system}},
             QJsonObject{{"role", "user"}, {"content", b.name + "\n" + text}},
         }},
    };
    if (!m_aiNam) m_aiNam = new QNetworkAccessManager(this);
    QNetworkRequest req = aiAuthRequest(m_aiNam, QUrl(base + "/chat/completions"), key);
    req.setTransferTimeout(60000);
    m_aiBusy = true;
    showToast("🤖 در حال گرفتن خلاصه و تگ...", 3000);
    auto* reply = m_aiNam->post(req, QJsonDocument(payload).toJson());
    connect(reply, &QNetworkReply::finished, this, [this, reply, id] {
        m_aiBusy = false;
        reply->deleteLater();
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError) {
            showToast(aiErrorText(code, reply), 4500);
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        const QJsonArray choices = doc.object()["choices"].toArray();
        if (choices.isEmpty()) { showToast("پاسخ خالی از سرور AI", 3500); return; }
        const QString content = choices.first().toObject()["message"].toObject()["content"].toString();
        const int open = content.indexOf(QLatin1Char('{'));
        const int close = content.lastIndexOf(QLatin1Char('}'));
        if (open < 0 || close <= open) { showToast("پاسخ AI قابل خواندن نبود", 3500); return; }
        const QJsonDocument inner = QJsonDocument::fromJson(QStringView(content).mid(open, close - open + 1).toUtf8());
        if (!inner.isObject()) { showToast("پاسخ AI قابل خواندن نبود", 3500); return; }
        const QString summary = inner.object()["summary"].toString().trimmed();
        const int j = indexOf(id);
        if (j < 0) return;
        QStringList newTags;
        for (const auto& v : inner.object()["tags"].toArray()) {
            const QString t = v.toString().trimmed();
            if (!t.isEmpty() && !newTags.contains(t)) newTags << t;
        }
        if (!summary.isEmpty())
            m_items[j].note = m_items[j].note.isEmpty() ? summary : summary + "\n\n" + m_items[j].note;
        for (const QString& t : newTags)
            if (!m_items[j].tags.contains(t)) m_items[j].tags << t;
        persist();
        if (auto* c = m_cards.value(id)) c->setBookmark(m_items[j]);
        refresh(true);
        showToast(QString("🤖 خلاصه اضافه شد و %1 تگ پیشنهاد شد").arg(newTags.size()), 3500);
    });
}

void MainWindow::mergeRemote(const SyncData& d) {
    bool changed = false;
    QStringList toFetch;

    // 1) tombstones: newer deletes win over older edits
    for (auto it = d.deleted.begin(); it != d.deleted.end(); ++it) {
        const QString key = it.key();
        const qint64 t = it.value();
        if (m_deleted.value(key, 0) < t) m_deleted.insert(key, t);
        if (key.startsWith("col:")) {
            const int ci = collectionIndex(key.mid(4));
            if (ci >= 0 && m_collections[ci].modified <= t) {
                for (auto& b : m_items) if (b.collection == m_collections[ci].id) b.collection.clear();
                if (m_collectionFilter == m_collections[ci].id) m_collectionFilter.clear();
                m_collections.removeAt(ci);
                changed = true;
            }
            continue;
        }
        const int i = indexOf(key);
        if (i >= 0 && m_items[i].modified <= t) {
            if (BookmarkCard* c = m_cards.take(key)) { c->hide(); c->deleteLater(); }
            m_items.removeAt(i);
            changed = true;
        }
    }

    // 2) bookmarks: newest `modified` wins; nothing is ever dropped on a conflict
    for (const Bookmark& rb : d.items) {
        const qint64 tomb = m_deleted.value(rb.id, 0);
        if (tomb && tomb >= rb.modified) continue;
        const int i = indexOf(rb.id);
        if (i < 0) {
            bool dup = false;                              // same site added on both machines
            for (const auto& b : std::as_const(m_items)) if (urlKey(b.url) == urlKey(rb.url)) { dup = true; break; }
            if (dup) continue;
            m_items.append(rb);
            if (rb.imagePath.isEmpty() && rb.iconPath.isEmpty()) toFetch << rb.id;
            changed = true;
        } else if (rb.modified > m_items[i].modified) {
            Bookmark nb = rb;
            if (nb.imagePath.isEmpty()) nb.imagePath = m_items[i].imagePath;
            if (nb.iconPath.isEmpty()) nb.iconPath = m_items[i].iconPath;
            m_items[i] = nb;
            if (auto* c = m_cards.value(nb.id)) c->setBookmark(nb);
            changed = true;
        }
    }

    // 3) collections
    for (const Collection& rc : d.collections) {
        const qint64 tomb = m_deleted.value("col:" + rc.id, 0);
        if (tomb && tomb >= rc.modified) continue;
        const int ci = collectionIndex(rc.id);
        if (ci < 0) { m_collections << rc; changed = true; }
        else if (rc.modified > m_collections[ci].modified) { m_collections[ci] = rc; changed = true; }
    }
    if (!changed) return;

    for (auto& b : m_items)                                // drop links to collections that no longer exist
        if (!b.collection.isEmpty() && collectionIndex(b.collection) < 0) b.collection.clear();
    Storage::save(m_items);
    Storage::saveCollections(m_collections);
    Storage::saveDeleted(m_deleted);
    rehash();                                              // merged state is not a new local edit
    refreshCollections();
    if (!m_firstShow) refresh(true);
    m_sync->schedule();
    if (!m_firstShow) showToast("☁️  لینک‌ها از یه دستگاه دیگه به‌روز شدن", 2600);
    for (const auto& id : std::as_const(toFetch)) startFetch(id);
}

// ============================== auto-update ==============================
// Contract: RELEASING.md (tag vX.Y on GitHub, Setup + portable assets).
// Checks are silent unless the user asked (button / palette / tray).

void MainWindow::checkForUpdates(bool manual) {
    if (!m_updater || m_updater->isChecking()) return;
    if (!manual) {
        if (!m_autoUpdate) return;
        if (QDateTime::currentSecsSinceEpoch() - m_updateLastCheck <= 20LL * 3600) return;  // at most daily
    }
    if (manual) {
        if (!isVisible()) bringToFront();
        setUpdateStatus(QStringLiteral("در حال بررسی..."));
    }
    m_updater->check(manual);
}

void MainWindow::setUpdateStatus(const QString& text) {
    m_updateStatus = text;
    if (m_settings) m_settings->setUpdateStatus(text);
}

QString MainWindow::updateStatusText() const {
    const QString cur = UpdateChecker::currentVersion();
    if (m_updater && m_updater->lastUpdate().isValid())
        return QStringLiteral("✨ نسخهٔ %1 آماده‌ست (نسخهٔ فعلی: %2)").arg(m_updater->lastUpdate().version, cur);
    if (m_updateLastCheck > 0) {
        const QString when = QDateTime::fromSecsSinceEpoch(m_updateLastCheck).toString(QStringLiteral("yyyy/MM/dd  HH:mm"));
        return QStringLiteral("به‌روزی ✓  ·  نسخهٔ %1  ·  آخرین بررسی: %2").arg(cur, when);
    }
    return QStringLiteral("نسخهٔ فعلی: %1  ·  هنوز بررسی نشده").arg(cur);
}

// Small markdown cleanup so release notes read fine inside a message box.
static QString plainNotes(QString s) {
    s.replace(QLatin1String("**"), QStringLiteral(""));
    s.replace(QLatin1String("__"), QStringLiteral(""));
    s.replace(QLatin1String("`"), QStringLiteral(""));
    QString out;
    const QStringList lines = s.split('\n');
    for (QString line : lines) {
        line = line.trimmed();
        while (line.startsWith('#') || line.startsWith('-') || line.startsWith('*')) line = line.mid(1).trimmed();
        if (!line.isEmpty()) out += line + '\n';
        if (out.size() > 700) break;
    }
    return out.trimmed();
}

void MainWindow::promptUpdate() {
    if (!m_updater || !m_updater->lastUpdate().isValid()) return;
    const UpdateInfo info = m_updater->lastUpdate();
    bringToFront();

    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("به‌روزرسانی جدید"));
    box.setIcon(QMessageBox::Information);
    QString text = QStringLiteral("نسخهٔ <b>%1</b> منتشر شده (نسخهٔ فعلی %2).")
                       .arg(info.version, UpdateChecker::currentVersion());
    const QString notes = plainNotes(info.notes);
    if (!notes.isEmpty()) text += QStringLiteral("<br><br>%1").arg(notes.toHtmlEscaped().replace(QLatin1String("\n"), QStringLiteral("<br>")));
    box.setText(text);
    box.setTextFormat(Qt::RichText);

    QPushButton* pageBtn = nullptr;
    QPushButton* laterBtn = nullptr;
    QPushButton* installBtn = nullptr;
    if (!info.portableUrl.isEmpty())
        installBtn = box.addButton(QStringLiteral("⬇  به‌روزرسانی درون برنامه"), QMessageBox::AcceptRole);
    else if (!info.setupUrl.isEmpty())
        installBtn = box.addButton(QStringLiteral("⬇  به‌روزرسانی بی‌صدا"), QMessageBox::AcceptRole);
    else
        pageBtn = box.addButton(QStringLiteral("مشاهده در گیت‌هاب"), QMessageBox::AcceptRole);
    if (installBtn && !info.pageUrl.isEmpty())
        pageBtn = box.addButton(QStringLiteral("صفحهٔ انتشار"), QMessageBox::ActionRole);
    laterBtn = box.addButton(QStringLiteral("بعداً یادآوری کن"), QMessageBox::RejectRole);
    box.setDefaultButton(installBtn ? installBtn : (pageBtn ? pageBtn : laterBtn));
    box.exec();

    const QAbstractButton* clicked = box.clickedButton();
    if (installBtn && clicked == installBtn) {
        startUpdateDownload(info.portableUrl.isEmpty());
    } else if (pageBtn && clicked == pageBtn) {
        QDesktopServices::openUrl(QUrl(info.pageUrl));
    } else if (laterBtn && clicked == laterBtn) {
        QSettings().setValue("updateSkippedVersion", info.version);   // quiet until a newer one exists
    }
}

void MainWindow::startUpdateDownload(bool useSetup) {
    if (!m_updater) return;
    if (useSetup ? m_updater->lastUpdate().setupUrl.isEmpty()
                 : m_updater->lastUpdate().portableUrl.isEmpty()) return;
    if (m_updateProgress) return;
    m_updateProgress = new QProgressDialog(QStringLiteral("در حال دانلود به‌روزرسانی..."), QStringLiteral("لغو"), 0, 0, this);
    m_updateProgress->setWindowTitle(QStringLiteral("به‌روزرسانی LinkVault"));
    m_updateProgress->setWindowModality(Qt::WindowModal);
    m_updateProgress->setAutoClose(false);
    m_updateProgress->setAutoReset(false);
    connect(m_updateProgress, &QProgressDialog::canceled, this, [this] {
        auto* dlg = m_updateProgress;            // tidy up now; the abort itself lands in finished()
        m_updateProgress = nullptr;
        if (dlg) { dlg->close(); dlg->deleteLater(); }
        m_updater->cancelDownload();
    });
    m_updateProgress->show();
    if (useSetup) m_updater->downloadSetup(m_updater->lastUpdate());
    else m_updater->downloadPortable(m_updater->lastUpdate());
}
