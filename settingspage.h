#pragma once
#include <QKeySequence>
#include <QList>
#include <QWidget>

class QLabel;
class QVBoxLayout;
class QFrame;
class QPushButton;
class QKeySequenceEdit;
class QLineEdit;
class QComboBox;
class ToggleSwitch;
class SegmentedControl;

struct SettingsState {
    int themeMode = 0;
    int accent = 0;               // Theme accent preset (v3.3)
    int bgScheme = 0;             // background shell (v3.4)
    int radius = 1;               // corner roundness 0/1/2 (v3.4)
    bool autoStart = false, animations = true, minimizeOnOpen = false, useClipboard = true;
    bool mica = false, micaSupported = false;
    bool closeToTray = false;
    bool linkCheck = true;
    bool autoUpdate = true;
    bool hotkeysSupported = false;
    QKeySequence quickAddKey, paletteKey;
    QString syncFolder, syncStatus, linkStatus, updateStatus, appVersion;
    QString webdavUrl, webdavUser, webdavPass, aiApiKey, aiApiBase, aiApiModel;
    bool internalBrowser = true, autoArchive = true;   // v3.6
    int total = 0, pinned = 0;
};

// Full in-app settings page (replaces the old popup dialog)
class SettingsPage : public QWidget {
    Q_OBJECT
public:
    explicit SettingsPage(QWidget* parent = nullptr);
    void sync(const SettingsState& s);
    void setHotkeyError(int which, const QString& error);   // 1 quick add, 2 palette; empty = ok
    void setLinkStatus(const QString& text);
    void setUpdateStatus(const QString& text);
    void setSyncStatus(const QString& folder, const QString& status);
    void setAiStatus(const QString& text, bool error = false);
    void setAiModels(const QStringList& models);

signals:
    void backRequested();
    void themeModeChanged(int mode);          // 0 light, 1 dark, 2 system
    void accentChanged(int index);            // Theme accent preset (v3.3)
    void bgSchemeChanged(int index);          // background shell (v3.4)
    void radiusChanged(int index);            // corner roundness (v3.4)
    void autoStartChanged(bool on);
    void animationsChanged(bool on);
    void minimizeOnOpenChanged(bool on);
    void clipboardChanged(bool on);
    void micaChanged(bool on);
    void closeToTrayChanged(bool on);
    void linkCheckChanged(bool on);
    void checkLinksNowRequested();
    void autoUpdateChanged(bool on);
    void checkUpdateNowRequested();
    void quickAddKeyChanged(const QKeySequence& k);
    void paletteKeyChanged(const QKeySequence& k);
    void syncChooseRequested();
    void syncDisableRequested();
    void syncNowRequested();
    void openFolderRequested();
    void webdavSettingsChanged(const QString& url, const QString& user, const QString& pass);
    void aiSettingsChanged(const QString& apiKey, const QString& base, const QString& model);
    void aiTestRequested();
    void aiFetchModelsRequested();
    void internalBrowserChanged(bool on);
    void autoArchiveChanged(bool on);
    void resetSettingsRequested();
    void exportRequested();
    void importRequested();

private:
    void applySettingsFilter(const QString& query);
    QFrame* makeCard(const QString& title, QVBoxLayout** body);
    QLabel* addRow(QVBoxLayout* body, const QString& title, const QString& desc, QWidget* control);
    QWidget* makeKeyEditor(QKeySequenceEdit** edit, int which);
    SegmentedControl* m_theme;
    ToggleSwitch* m_anim;
    ToggleSwitch* m_mica;
    QLabel* m_micaDesc = nullptr;
    ToggleSwitch* m_auto;
    ToggleSwitch* m_min;
    ToggleSwitch* m_clip;
    ToggleSwitch* m_tray;
    ToggleSwitch* m_check;
    ToggleSwitch* m_autoUpdate = nullptr;
    ToggleSwitch* m_intBrowser = nullptr;
    ToggleSwitch* m_autoArchive = nullptr;
    QLineEdit* m_settingsSearch = nullptr;
    QFrame* m_curCard = nullptr;
    struct FilterEntry { QString hay; QWidget* row = nullptr; QWidget* sep = nullptr; QFrame* card = nullptr; };
    QList<FilterEntry> m_filterRows;
    QList<QFrame*> m_filterCards;
    QLabel* m_updateStatus = nullptr;
    QLabel* m_linkStatus = nullptr;
    QKeySequenceEdit* m_quickKey = nullptr;
    QKeySequenceEdit* m_paletteKey = nullptr;
    QLabel* m_quickDesc = nullptr;
    QLabel* m_paletteDesc = nullptr;
    QLineEdit* m_webdavUrl = nullptr;
    QLineEdit* m_webdavUser = nullptr;
    QLineEdit* m_webdavPass = nullptr;
    QLabel* m_webdavStatus = nullptr;
    QLineEdit* m_aiKey = nullptr;
    QLineEdit* m_aiBase = nullptr;
    QComboBox* m_aiPreset = nullptr;
    QComboBox* m_aiModelCombo = nullptr;
    QLabel* m_aiStatus = nullptr;
    QComboBox* m_bgSchemeCombo = nullptr;
    SegmentedControl* m_radiusSeg = nullptr;
    QList<QPushButton*> m_accentBtns;
    QLabel* m_syncDesc = nullptr;
    QPushButton* m_syncChoose = nullptr;
    QPushButton* m_syncOff = nullptr;
    QPushButton* m_syncNow = nullptr;
    QLabel* m_stats = nullptr;
    QLabel* m_about = nullptr;
    bool m_syncing = false;
};
