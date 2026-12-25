#pragma once
#include <QMainWindow>
#include <QHash>
#include <QKeySequence>
#include <QSet>
#include <QStringList>
#include "bookmark.h"
#include "popups.h"
#include "sync.h"
#include "updater.h"
#include "webdav.h"

class QLabel;
class QMenu;
class QPushButton;
class QScrollArea;
class QSystemTrayIcon;
class QTimer;
class QVBoxLayout;
class BookmarkCard;
class AddCard;
class ThumbnailFetcher;
class Backdrop;
class TitleBar;
class SlideStack;
class SettingsPage;
struct SettingsState;
class SearchBox;
class SegmentedControl;
class CardGrid;
class CollectionBar;
class Toast;
class GlobalHotkeys;
class LinkChecker;
class InternalBrowser;
class QProgressDialog;
class QNetworkReply;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    void bringToFront();
    Q_INVOKABLE void toggleFullScreen();
    void showQuickAdd();
    void showPalette();
    void handleExternalAdd(const QString& url, const QString& title, const QString& collectionName = {});   // lv://add?... deep link

protected:
    bool eventFilter(QObject* obj, QEvent* ev) override;
    void closeEvent(QCloseEvent* e) override;
    void changeEvent(QEvent* e) override;
    void showEvent(QShowEvent* e) override;
    void moveEvent(QMoveEvent* e) override;
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;

private:
    QWidget* buildHome();
    void connectSettings();
    SettingsState settingsState() const;

    // view
    void refresh(bool animate);
    int matchScore(const Bookmark& b, const QStringList& tokens) const;
    bool passesQuery(const Bookmark& b, const QStringList& normTokens) const;   // words + site:/tag:/is: operators
    static QStringList queryWordTokens(const QStringList& normTokens);          // tokens minus operators
    bool matchesSmartRule(const Bookmark& b, const QString& rule) const;        // smart-collection membership
    bool isSmartCollection(const QString& id) const;
    QString suggestedCollection(const QString& url, const QString& name) const;
    BookmarkCard* ensureCard(const Bookmark& b);
    void smoothScrollTo(int value);
    void showToast(const QString& text, int msec = 2200);
    void updateSortButton();
    void showSortMenu();

    // pages / theme
    void openSettings();
    void goHome();
    bool resolveDark() const;
    void applyTheme(bool crossfade);

    // actions
    enum class AddResult { Added, Duplicate, Invalid };
    AddResult addBookmarkData(const QString& url, const QString& name, const QString& collection, QString* outName);
    void addBookmark();
    void onOpen(const QString& id);
    void onEdit(const QString& id);
    void onDelete(const QString& id);
    void restoreBookmark(const QString& id);
    void purgeBookmark(const QString& id);
    void emptyTrash();
    void editTags(const QString& id);
    void showSimilar(const QString& id);
    void openArchive(const QString& id);
    void showStats();
    void aiSummarize(const QString& id);
    void openInternalBrowser(const QString& url);
    void resetSettings();
    void aiTestConnection();                       // settings: tiny ping to the configured API
    void aiFetchModels();                          // settings: GET {base}/models -> model combo
    QString aiErrorText(int httpCode, QNetworkReply* reply) const;   // friendly Persian AI errors
    bool applyPortableUpdate(const QString& extractedDir, QString& error);  // in-app self-update swap
    void onCopy(const QString& id);
    void togglePin(const QString& id);
    void undoDelete();
    void commitPendingDelete();
    void exportData();
    void importData();

    // persistence: saves everything, stamps `modified` on changed items, schedules sync
    void persist();
    void rehash();                                   // remember current state without stamping
    QByteArray itemHash(const Bookmark& b) const;

    // thumbnails (small queue so a big import doesn't open 100 connections)
    void startFetch(const QString& id);
    void pumpFetches();
    void onFetched(const QString& id, const QString& cover, const QString& icon, const QString& title, const QString& html);

    // collections
    void refreshCollections();
    int collectionIndex(const QString& id) const;
    QColor collectionColor(const QString& id) const;
    QString collectionLabel(const QString& id) const;
    void newCollection(const QString& assignBookmark = {});
    void editCollection(const QString& id);
    void deleteCollection(const QString& id);
    void moveToCollection(const QString& bookmarkId, const QString& collectionId);
    void showCollectionMenu(const QString& id, const QPoint& globalPos);
    void extendCardMenu(QMenu& menu, const QString& id);

    // link health & reminders
    void checkLinks(bool force);
    void onLinkChecked(const QString& id, int health, const QString& redirect);
    void setReminder(const QString& id, qint64 when);
    void checkReminders();

    // auto-update (GitHub Releases; see updater.h / RELEASING.md)
    void checkForUpdates(bool manual);
    void promptUpdate();
    void startUpdateDownload(bool useSetup = false);   // portable zip, or silent Setup fallback
    QString updateStatusText() const;
    void setUpdateStatus(const QString& text);

    // tray, global hotkeys, palette
    void setupTray();
    void quitApp();
    void applyHotkeys(bool report);
    QList<PaletteItem> paletteQuery(const QString& text);
    void onPaletteActivated(const PaletteItem& item, bool copyOnly);

    // Mica-style material & sync
    bool micaSupported() const;
    void updateMaterial();
    SyncData syncSnapshot() const;
    void mergeRemote(const SyncData& d);
    void chooseSyncFolder();
    QString syncStatusText() const;

    int indexOf(const QString& id) const;
    Qt::Edges edgesAt(const QPoint& pos) const;
    void updateFrameState();
    void applyNativeFrame();      // Windows: give the frameless window a real caption style -> DWM animations

    QList<Bookmark> m_items;
    QList<Collection> m_collections;
    QHash<QString, qint64> m_deleted;
    QHash<QString, QByteArray> m_hashes;
    QHash<QString, BookmarkCard*> m_cards;
    QStringList m_visibleOrder;
    QSet<QString> m_autoName, m_loading;
    QStringList m_fetchQueue;
    int m_activeFetches = 0;

    struct PendingDelete { Bookmark b; int index = -1; bool active = false; } m_pending;

    Backdrop* m_backdrop = nullptr;
    TitleBar* m_titleBar = nullptr;
    QVBoxLayout* m_outer = nullptr;
    SlideStack* m_stack = nullptr;
    SettingsPage* m_settings = nullptr;
    SearchBox* m_search = nullptr;
    QTimer* m_searchTimer = nullptr;
    SegmentedControl* m_filter = nullptr;
    CollectionBar* m_colBar = nullptr;
    QPushButton* m_sortBtn = nullptr;
    QPushButton* m_emptyTrashBtn = nullptr;
    QLabel* m_resultLabel = nullptr;
    QLabel* m_count = nullptr;
    QScrollArea* m_scroll = nullptr;
    CardGrid* m_grid = nullptr;
    QLabel* m_pinHeader = nullptr;
    QLabel* m_allHeader = nullptr;
    AddCard* m_addCard = nullptr;
    QWidget* m_emptyBox = nullptr;
    QLabel* m_emptyTitle = nullptr;
    QLabel* m_emptyText = nullptr;
    QPushButton* m_emptyBtn = nullptr;
    Toast* m_toast = nullptr;
    ThumbnailFetcher* m_fetcher = nullptr;
    LinkChecker* m_checker = nullptr;
    UpdateChecker* m_updater = nullptr;
    QProgressDialog* m_updateProgress = nullptr;
    QString m_updateZipPath;                       // portable zip being installed (for cleanup)
    QTimer* m_updateTimer = nullptr;
    SyncManager* m_sync = nullptr;
    WebDavSync* m_webdav = nullptr;
    QTimer* m_webdavTimer = nullptr;
    QNetworkAccessManager* m_aiNam = nullptr;
    InternalBrowser* m_browser = nullptr;
    bool m_aiBusy = false;
    GlobalHotkeys* m_hotkeys = nullptr;
    QuickAddPanel* m_quickAdd = nullptr;
    CommandPalette* m_palette = nullptr;
    QSystemTrayIcon* m_tray = nullptr;
    QMenu* m_trayMenu = nullptr;
    QTimer* m_checkTimer = nullptr;
    QTimer* m_reminderTimer = nullptr;
    QTimer* m_materialTimer = nullptr;

    bool m_dark = false;
    bool m_nativeStyled = false;
    bool m_firstShow = true;
    bool m_wasMaximized = false;  // state to return to when leaving full screen
    int m_themeMode = 0;          // 0 light, 1 dark, 2 follow system
    int m_accent = 0;             // Theme accent preset index (v3.3)
    int m_bgScheme = 0;           // Theme background shell (v3.4)
    int m_radius = 1;             // corner roundness 0 sharp / 1 normal / 2 round (v3.4)
    int m_sort = 0;               // 0 newest, 1 oldest, 2 name, 3 most opened, 4 recently opened
    int m_filterMode = 0;         // 0 all, 1 pinned only, 2 problems, 3 trash
    QString m_collectionFilter;   // empty = all collections
    bool m_minimizeOnOpen = false;
    bool m_useClipboard = true;
    bool m_internalBrowser = true;   // open links in the built-in browser (v3.6)
    bool m_autoArchive = true;       // save an offline page copy while fetching (v3.6)
    bool m_mica = false;
    bool m_closeToTray = false;
    bool m_trayHintShown = false;
    bool m_quitting = false;
    bool m_linkCheck = true;
    bool m_autoUpdate = true;
    qint64 m_updateLastCheck = 0; // epoch seconds of the last successful update check
    QString m_updateStatus;       // shown on the settings page
    bool m_updatePromptPending = false;  // found while hidden in tray; prompt on tray click
    int m_checkFound = 0;         // problems found in the running check (for the summary toast)
    bool m_checkManual = false;
    QKeySequence m_quickKey, m_paletteKey;
    QString m_lastNotified;       // bookmark id of the last reminder balloon
};
