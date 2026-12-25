#include "settingspage.h"
#include "widgets.h"
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeySequenceEdit>
#include <QLineEdit>
#include <QComboBox>
#include <QButtonGroup>
#include "theme.h"
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QVBoxLayout>

static QString settingsNorm(QString s) {
    s = s.toLower();
    s.replace(QChar(0x064A), QChar(0x06CC));
    s.replace(QChar(0x0643), QChar(0x06A9));
    s.remove(QChar(0x200C));
    return s.simplified();
}

static const char* kQuickDesc = "از هر جای ویندوز، لینک کپی‌شده رو سریع ذخیره کن";
static const char* kPaletteDesc = "پنجره‌ی جستجو و باز کردن سریع لینک‌ها از هر جای ویندوز (داخل برنامه: Ctrl+K)";

SettingsPage::SettingsPage(QWidget* parent) : QWidget(parent) {
    setObjectName("page");
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 4, 12, 4);
    root->setSpacing(16);

    // ---- header ----
    auto* header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 12, 0);
    header->setSpacing(10);
    auto* back = new QPushButton("→   بازگشت");
    back->setObjectName("ghost");
    back->setCursor(Qt::PointingHandCursor);
    back->setToolTip("بازگشت (Esc)");
    connect(back, &QPushButton::clicked, this, &SettingsPage::backRequested);
    auto* titleBox = new QVBoxLayout;
    titleBox->setSpacing(0);
    auto* title = new QLabel("تنظیمات");
    title->setObjectName("appTitle");
    auto* sub = new QLabel("LinkVault رو همون‌جوری که دوست داری کن");
    sub->setObjectName("muted");
    titleBox->addWidget(title);
    titleBox->addWidget(sub);
    header->addLayout(titleBox);
    header->addStretch();
    m_settingsSearch = new QLineEdit;
    m_settingsSearch->setPlaceholderText("🔍  جستجو در تنظیمات...");
    m_settingsSearch->setClearButtonEnabled(true);
    m_settingsSearch->setFixedWidth(230);
    connect(m_settingsSearch, &QLineEdit::textChanged, this, &SettingsPage::applySettingsFilter);
    header->addWidget(m_settingsSearch);
    header->addWidget(back);
    root->addLayout(header);

    // ---- scrollable centered column ----
    auto* scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    auto* holder = new QWidget;
    holder->setObjectName("gridHolder");
    auto* hl = new QHBoxLayout(holder);
    hl->setContentsMargins(0, 0, 12, 24);
    auto* column = new QWidget;
    column->setObjectName("gridHolder");
    column->setMaximumWidth(760);
    auto* cl = new QVBoxLayout(column);
    cl->setContentsMargins(0, 0, 0, 0);
    cl->setSpacing(16);
    hl->addStretch(1);
    hl->addWidget(column, 100);
    hl->addStretch(1);
    scroll->setWidget(holder);
    root->addWidget(scroll, 1);

    auto toggle = [this](ToggleSwitch** out, void (SettingsPage::*sig)(bool)) {
        auto* t = new ToggleSwitch;
        connect(t, &QAbstractButton::toggled, this, [this, sig](bool on) { if (!m_syncing) emit (this->*sig)(on); });
        *out = t;
        return t;
    };
    auto button = [](const QString& text) {
        auto* b = new QPushButton(text);
        b->setCursor(Qt::PointingHandCursor);
        return b;
    };

    // ---- appearance ----
    QVBoxLayout* body = nullptr;
    cl->addWidget(makeCard("🎨  ظاهر", &body));
    m_theme = new SegmentedControl({"☀️  روز", "🌙  شب", "💻  سیستم"});
    connect(m_theme, &SegmentedControl::currentChanged, this, [this](int i) { if (!m_syncing) emit themeModeChanged(i); });
    addRow(body, "تم برنامه", "روشن، تیره یا هماهنگ با تم ویندوز", m_theme);
    {   // accent swatches (v3.3): round color buttons, one accent for the whole UI
        auto* accentBox = new QWidget;
        auto* ah = new QGridLayout(accentBox);
        ah->setContentsMargins(0, 0, 0, 0);
        ah->setHorizontalSpacing(8);
        ah->setVerticalSpacing(8);
        auto* group = new QButtonGroup(this);
        group->setExclusive(true);
        int nAccent = 0;
        const Theme::AccentPreset* presets = Theme::accentPresets(&nAccent);
        for (int i = 0; i < nAccent; ++i) {
            auto* b = new QPushButton(accentBox);
            b->setCheckable(true);
            b->setFixedSize(30, 30);
            b->setCursor(Qt::PointingHandCursor);
            b->setToolTip(QString::fromUtf8(presets[i].name));
            const QString hex = QString::fromLatin1(presets[i].dark);
            b->setStyleSheet("QPushButton { background: " + hex + "; border: 2px solid " + hex +
                             "; border-radius: 15px; padding: 0; }"
                             "QPushButton:checked { border: 3px solid white; }"
                             "QPushButton:hover { border: 3px solid rgba(128,128,128,160); }");
            group->addButton(b, i);
            ah->addWidget(b, i / 6, i % 6);
            m_accentBtns << b;
        }
        connect(group, QOverload<int>::of(&QButtonGroup::idClicked), this, [this](int id) {
            if (!m_syncing) emit accentChanged(id);
        });
        addRow(body, "رنگ تأکیدی", "۱۲ رنگ: بنفش، کهربایی، زمردی، صورتی، آبی، فیروزه‌ای، سرخ، نارنجی، لیمویی، نیلی، ارغوانی، رز", accentBox);
        m_bgSchemeCombo = new QComboBox;
        {
            int nScheme = 0;
            const Theme::BgScheme* schemes = Theme::bgSchemes(&nScheme);
            for (int i = 0; i < nScheme; ++i)
                m_bgSchemeCombo->addItem(QString::fromUtf8(schemes[i].name));
        }
        m_bgSchemeCombo->setToolTip("رنگ‌بندی پس‌زمینه و کارت‌ها (با رنگ تأکیدی ترکیب می‌شود)");
        connect(m_bgSchemeCombo, QOverload<int>::of(&QComboBox::activated), this,
                [this](int idx) { if (!m_syncing) emit bgSchemeChanged(idx); });
        addRow(body, "پوستهٔ پس‌زمینه", "اقیانوس، جنگل، غروب، رز، نیمه‌شب، مونو و پیش‌فرض — در هر دو حالت روشن و تیره", m_bgSchemeCombo);
        m_radiusSeg = new SegmentedControl({"تیز", "معمولی", "گرد"});
        connect(m_radiusSeg, &SegmentedControl::currentChanged, this,
                [this](int i) { if (!m_syncing) emit radiusChanged(i); });
        addRow(body, "گردی لبه‌ها", "گوشهٔ کارت‌ها، دکمه‌ها و منوها چقدر گرد باشند", m_radiusSeg);
    }
    m_micaDesc = addRow(body, "پس‌زمینه‌ی شیشه‌ای (Mica)",
                        "رنگ‌های والپیپر ویندوز، محو و نرم، پشت برنامه دیده میشه", toggle(&m_mica, &SettingsPage::micaChanged));
    addRow(body, "انیمیشن‌ها", "حرکت نرم کارت‌ها و صفحه‌ها. روی سیستم ضعیف می‌تونی خاموشش کنی",
           toggle(&m_anim, &SettingsPage::animationsChanged));

    // ---- behaviour ----
    cl->addWidget(makeCard("⚡  رفتار برنامه", &body));
    addRow(body, "اجرای خودکار", "وقتی کامپیوتر روشن شد، LinkVault خودش باز بشه",
           toggle(&m_auto, &SettingsPage::autoStartChanged));
    addRow(body, "با بستن، بره توی System Tray", "برنامه بسته نمیشه و میانبرها و یادآوری‌ها کار می‌کنن",
           toggle(&m_tray, &SettingsPage::closeToTrayChanged));
    addRow(body, "کوچک شدن بعد از باز کردن لینک", "بعد از باز کردن یه سایت، پنجره بره پایین",
           toggle(&m_min, &SettingsPage::minimizeOnOpenChanged));
    addRow(body, "پر کردن خودکار از کلیپ‌بورد", "اگه لینکی کپی کرده باشی، موقع افزودن خودش وارد میشه",
           toggle(&m_clip, &SettingsPage::clipboardChanged));
    addRow(body, "مرورگر داخلی", "لینک‌ها داخل خود LinkVault باز بشن (یه مرورگر ساده)؛ خاموشش کنی با مرورگر پیش‌فرض ویندوز باز می‌شن",
           toggle(&m_intBrowser, &SettingsPage::internalBrowserChanged));
    addRow(body, "نسخهٔ آفلاین خودکار", "متن صفحه‌ها موقع گرفتن عنوان و عکس، خودکار برای خواندن بدون اینترنت ذخیره بشه",
           toggle(&m_autoArchive, &SettingsPage::autoArchiveChanged));

    // ---- global hotkeys ----
    cl->addWidget(makeCard("🌍  میانبرهای سراسری", &body));
    m_quickDesc = addRow(body, "افزودن سریع", kQuickDesc, makeKeyEditor(&m_quickKey, 1));
    m_paletteDesc = addRow(body, "جستجوی سریع (پالت فرمان)", kPaletteDesc, makeKeyEditor(&m_paletteKey, 2));

    // ---- links ----
    cl->addWidget(makeCard("🔗  سلامت لینک‌ها", &body));
    addRow(body, "بررسی خودکار لینک‌ها", "روزی یک بار، بی‌صدا چک میشه کدوم لینک‌ها خراب شدن یا منتقل شدن",
           toggle(&m_check, &SettingsPage::linkCheckChanged));
    auto* checkNow = button("🔍  الان بررسی کن");
    connect(checkNow, &QPushButton::clicked, this, &SettingsPage::checkLinksNowRequested);
    m_linkStatus = addRow(body, "بررسی دستی", QString(), checkNow);

    // ---- sync ----
    cl->addWidget(makeCard("☁️  سینک بین دستگاه‌ها", &body));
    auto* syncBtns = new QWidget;
    auto* sb = new QHBoxLayout(syncBtns);
    sb->setContentsMargins(0, 0, 0, 0);
    sb->setSpacing(8);
    m_syncChoose = button("📁  انتخاب پوشه");
    m_syncNow = button("⟳");
    m_syncNow->setToolTip("الان سینک کن");
    m_syncOff = button("قطع");
    connect(m_syncChoose, &QPushButton::clicked, this, &SettingsPage::syncChooseRequested);
    connect(m_syncNow, &QPushButton::clicked, this, &SettingsPage::syncNowRequested);
    connect(m_syncOff, &QPushButton::clicked, this, &SettingsPage::syncDisableRequested);
    sb->addWidget(m_syncNow);
    sb->addWidget(m_syncOff);
    sb->addWidget(m_syncChoose);
    m_syncDesc = addRow(body, "پوشه‌ی سینک",
                        "یه پوشه داخل OneDrive / Google Drive / Dropbox انتخاب کن تا لینک‌ها روی همه‌ی سیستم‌هات یکی باشن",
                        syncBtns);

    // ---- WebDAV sync (v3.2) ----
    cl->addWidget(makeCard("🌐  سینک WebDAV", &body));
    auto* davBox = new QWidget;
    auto* dv = new QVBoxLayout(davBox);
    dv->setContentsMargins(0, 0, 0, 0);
    dv->setSpacing(6);
    m_webdavUrl = new QLineEdit;
    m_webdavUrl->setPlaceholderText("https://dav.example.com/remote.php/dav/files/user/LinkVault/");
    m_webdavUrl->setLayoutDirection(Qt::LeftToRight);
    m_webdavUrl->setMinimumWidth(320);
    m_webdavUser = new QLineEdit;
    m_webdavUser->setPlaceholderText("نام کاربری");
    m_webdavPass = new QLineEdit;
    m_webdavPass->setPlaceholderText("رمز عبور (App Password)");
    m_webdavPass->setEchoMode(QLineEdit::Password);
    for (QLineEdit* e : {m_webdavUrl, m_webdavUser, m_webdavPass}) {
        dv->addWidget(e);
        connect(e, &QLineEdit::editingFinished, this, [this] {
            if (!m_syncing) emit webdavSettingsChanged(m_webdavUrl->text().trimmed(),
                                                       m_webdavUser->text().trimmed(),
                                                       m_webdavPass->text());
        });
    }
    m_webdavStatus = addRow(body, "WebDAV",
        "سرور WebDAV خودت (Nextcloud و...) را بده؛ سینک روی اون انجام می‌شه و پوشه‌ی سینک محلی بی‌کار می‌مونه",
        davBox);

    // ---- AI (optional, user's own key) ----
    cl->addWidget(makeCard("🤖  هوش مصنوعی (اختیاری)", &body));
    auto* aiBox = new QWidget;
    auto* av = new QVBoxLayout(aiBox);
    av->setContentsMargins(0, 0, 0, 0);
    av->setSpacing(6);

    // service presets fill base+model; "دلخواه" leaves whatever the user typed
    struct AiPreset { const char* base; const char* model; };
    static const AiPreset kAiPresets[] = {
        {"https://api.openai.com/v1", "gpt-4o-mini"},              // OpenAI
        {"https://openrouter.ai/api/v1", "openai/gpt-4o-mini"},    // OpenRouter
        {"https://api.groq.com/openai/v1", "llama-3.3-70b-versatile"}, // Groq
        {"https://api.deepseek.com/v1", "deepseek-chat"},          // DeepSeek
        {"http://localhost:11434/v1", "llama3.2"},                 // Ollama (local, no key)
    };
    m_aiPreset = new QComboBox;
    m_aiPreset->addItems({"OpenAI", "OpenRouter", "Groq", "DeepSeek", "Ollama (لوکال)", "دلخواه (خودم وارد می‌کنم)"});
    m_aiPreset->setToolTip("سرویس رو انتخاب کن تا آدرس و مدل پیش‌فرض پر بشن");
    av->addWidget(m_aiPreset);

    auto emitAi = [this] {
        if (m_syncing) return;
        emit aiSettingsChanged(m_aiKey->text().trimmed(), m_aiBase->text().trimmed(),
                               m_aiModelCombo->currentText().trimmed());
    };
    connect(m_aiPreset, QOverload<int>::of(&QComboBox::activated), this, [this, emitAi](int idx) {
        if (idx < 0 || idx >= int(sizeof(kAiPresets) / sizeof(kAiPresets[0]))) return;  // custom
        m_aiBase->setText(QLatin1String(kAiPresets[idx].base));
        const QString model = QLatin1String(kAiPresets[idx].model);
        if (m_aiModelCombo->findText(model) < 0) m_aiModelCombo->addItem(model);
        m_aiModelCombo->setCurrentText(model);
        emitAi();
    });

    // key row with a show/hide eye
    auto* keyRow = new QWidget;
    auto* kh = new QHBoxLayout(keyRow);
    kh->setContentsMargins(0, 0, 0, 0);
    kh->setSpacing(6);
    m_aiKey = new QLineEdit;
    m_aiKey->setPlaceholderText("کلید API خودت (برای Ollama لوکال لازم نیست)");
    m_aiKey->setEchoMode(QLineEdit::Password);
    m_aiKey->setLayoutDirection(Qt::LeftToRight);
    auto* eye = new QPushButton("👁");
    eye->setObjectName("ghost");
    eye->setCheckable(true);
    eye->setCursor(Qt::PointingHandCursor);
    eye->setToolTip("نمایش / مخفی کردن کلید");
    connect(eye, &QPushButton::toggled, this, [this](bool shown) {
        m_aiKey->setEchoMode(shown ? QLineEdit::Normal : QLineEdit::Password);
    });
    kh->addWidget(m_aiKey, 1);
    kh->addWidget(eye);
    av->addWidget(keyRow);

    m_aiBase = new QLineEdit;
    m_aiBase->setPlaceholderText("https://api.openai.com/v1");
    m_aiBase->setLayoutDirection(Qt::LeftToRight);
    av->addWidget(m_aiBase);

    // model row: editable combo (filled by the fetch button) + fetch action
    auto* modelRow = new QWidget;
    auto* mh = new QHBoxLayout(modelRow);
    mh->setContentsMargins(0, 0, 0, 0);
    mh->setSpacing(6);
    m_aiModelCombo = new QComboBox;
    m_aiModelCombo->setEditable(true);
    m_aiModelCombo->setLayoutDirection(Qt::LeftToRight);
    auto* fetchModels = button("📥 مدل‌ها");
    fetchModels->setToolTip("لیست مدل‌های این API رو بگیر و از لیست انتخاب کن");
    connect(fetchModels, &QPushButton::clicked, this, [this, emitAi] {
        m_aiKey->clearFocus(); m_aiBase->clearFocus();
        if (m_aiModelCombo->lineEdit()) m_aiModelCombo->lineEdit()->clearFocus();
        emitAi();
        emit aiFetchModelsRequested();
    });
    mh->addWidget(m_aiModelCombo, 1);
    mh->addWidget(fetchModels);
    av->addWidget(modelRow);

    auto* testBtn = button("🔍  تست اتصال");
    testBtn->setToolTip("یه درخواست کوچک به API می‌فرسته تا مطمئن بشی کلید و مدل درسته");
    connect(testBtn, &QPushButton::clicked, this, [this, emitAi] {
        m_aiKey->clearFocus(); m_aiBase->clearFocus();
        if (m_aiModelCombo->lineEdit()) m_aiModelCombo->lineEdit()->clearFocus();
        emitAi();
        emit aiTestRequested();
    });
    m_aiStatus = new QLabel;
    m_aiStatus->setObjectName("muted");
    m_aiStatus->setWordWrap(true);
    av->addWidget(testBtn);
    av->addWidget(m_aiStatus);

    connect(m_aiKey, &QLineEdit::editingFinished, this, emitAi);
    connect(m_aiBase, &QLineEdit::editingFinished, this, emitAi);
    if (m_aiModelCombo->lineEdit())
        connect(m_aiModelCombo->lineEdit(), &QLineEdit::editingFinished, this, emitAi);

    addRow(body, "کلید API",
           "با کلید خودت، از متن صفحه خلاصه و تگ پیشنهاد می‌گیرم (روی کارت: «خلاصه و تگ با AI»). چیزی بدون کلید فرستاده نمی‌شه.",
           aiBox);

    // ---- updates ----
    cl->addWidget(makeCard("🔄  به‌روزرسانی", &body));
    addRow(body, "بررسی خودکار به‌روزرسانی", "روزی یک بار، بی‌صدا آخرین نسخه‌ی منتشرشده رو از گیت‌هاب چک می‌کنه",
           toggle(&m_autoUpdate, &SettingsPage::autoUpdateChanged));
    auto* updateNow = button("🔍  بررسی الان");
    updateNow->setToolTip("همین حالا دنبال نسخه‌ی تازه بگرد");
    connect(updateNow, &QPushButton::clicked, this, &SettingsPage::checkUpdateNowRequested);
    m_updateStatus = addRow(body, "وضعیت", QString(), updateNow);

    // ---- data ----
    cl->addWidget(makeCard("💾  داده‌ها", &body));
    auto* folder = button("📁  باز کردن پوشه");
    connect(folder, &QPushButton::clicked, this, &SettingsPage::openFolderRequested);
    m_stats = addRow(body, "محل ذخیره‌سازی", QString(), folder);
    auto* exp = button("⬆  خروجی گرفتن");
    connect(exp, &QPushButton::clicked, this, &SettingsPage::exportRequested);
    addRow(body, "پشتیبان‌گیری", "همه‌ی لینک‌ها توی یه فایل JSON ذخیره میشن", exp);
    auto* imp = button("⬇  وارد کردن");
    connect(imp, &QPushButton::clicked, this, &SettingsPage::importRequested);
    addRow(body, "وارد کردن لینک‌ها", "از فایل پشتیبان LinkVault یا بوکمارک‌های خروجی کروم / فایرفاکس (HTML)", imp);
    auto* resetBtn = button("↺  بازنشانی تنظیمات");
    connect(resetBtn, &QPushButton::clicked, this, &SettingsPage::resetSettingsRequested);
    addRow(body, "بازنشانی تنظیمات", "همه‌ی تنظیمات به پیش‌فرض برمی‌گردن و برنامه ری‌استارت می‌شه (لینک‌ها دست نمی‌خورن)", resetBtn);

    // ---- shortcuts ----
    cl->addWidget(makeCard("⌨️  میانبرها", &body));
    auto* grid = new QGridLayout;
    grid->setContentsMargins(0, 10, 0, 6);
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(10);
    const QList<QPair<QString, QString>> keys = {
        {"Ctrl + N", "افزودن سایت"}, {"Ctrl + F", "جستجو"},
        {"Ctrl + K", "پالت فرمان"}, {"Enter", "باز کردن اولین نتیجه"},
        {"Esc", "پاک کردن جستجو / بازگشت"}, {"Ctrl + ,", "تنظیمات"},
        {"Ctrl + Z", "برگردوندن حذف"}, {"F11", "تمام صفحه"},
        {"کلیک راست", "منوی کارت"}, {"کشیدن کارت", "انتقال به کالکشن"},
    };
    for (int i = 0; i < keys.size(); ++i) {
        auto* k = new QLabel(keys[i].first);
        k->setObjectName("kbd");
        k->setLayoutDirection(Qt::LeftToRight);
        auto* d = new QLabel(keys[i].second);
        const int r = i / 2, c = (i % 2) * 3;
        grid->addWidget(k, r, c, Qt::AlignVCenter);
        grid->addWidget(d, r, c + 1, Qt::AlignVCenter);
    }
    grid->setColumnStretch(1, 1);
    grid->setColumnMinimumWidth(2, 24);
    grid->setColumnStretch(4, 1);
    body->addLayout(grid);

    // ---- about ----
    m_about = new QLabel("LinkVault  ·  ساخته شده با C++ و Qt 6");
    m_about->setObjectName("muted");
    m_about->setAlignment(Qt::AlignCenter);
    cl->addSpacing(4);
    cl->addWidget(m_about);
    cl->addStretch();
}

QWidget* SettingsPage::makeKeyEditor(QKeySequenceEdit** edit, int which) {
    auto* w = new QWidget;
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(6);
    auto* e = new QKeySequenceEdit;
    e->setLayoutDirection(Qt::LeftToRight);
    e->setFixedWidth(170);
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    e->setMaximumSequenceLength(1);
#endif
    auto* clear = new QPushButton("✕");
    clear->setToolTip("غیرفعال کردن این میانبر");
    clear->setCursor(Qt::PointingHandCursor);
    clear->setFixedWidth(40);
    auto emitChange = [this, e, which] {
        if (m_syncing) return;
        QKeySequence k = e->keySequence();
        if (k.count() > 1) { k = QKeySequence(k[0]); e->setKeySequence(k); }   // older Qt: keep first chord
        if (which == 1) emit quickAddKeyChanged(k); else emit paletteKeyChanged(k);
    };
    connect(e, &QKeySequenceEdit::editingFinished, this, emitChange);
    connect(clear, &QPushButton::clicked, this, [e, emitChange] { e->clear(); emitChange(); });
    h->addWidget(e);
    h->addWidget(clear);
    *edit = e;
    return w;
}

QFrame* SettingsPage::makeCard(const QString& title, QVBoxLayout** body) {
    auto* f = new QFrame;
    f->setObjectName("settingsCard");
    auto* v = new QVBoxLayout(f);
    v->setContentsMargins(24, 20, 24, 12);
    v->setSpacing(0);
    auto* t = new QLabel(title);
    t->setObjectName("cardTitle");
    v->addWidget(t);
    v->addSpacing(4);
    *body = v;
    m_curCard = f;
    m_filterCards << f;
    return f;
}

QLabel* SettingsPage::addRow(QVBoxLayout* body, const QString& title, const QString& desc, QWidget* control) {
    QFrame* sep = nullptr;
    if (body->count() > 2) {                       // separator between rows (title + spacing come first)
        sep = new QFrame;
        sep->setObjectName("sep");
        sep->setFixedHeight(1);
        body->addWidget(sep);
    }
    auto* row = new QWidget;
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(0, 12, 0, 12);
    h->setSpacing(18);
    auto* tv = new QVBoxLayout;
    tv->setSpacing(3);
    auto* t = new QLabel(title);
    t->setObjectName("rowTitle");
    auto* d = new QLabel(desc);
    d->setObjectName("muted");
    d->setWordWrap(true);
    tv->addWidget(t);
    tv->addWidget(d);
    h->addLayout(tv, 1);
    h->addWidget(control, 0, Qt::AlignVCenter);
    body->addWidget(row);
    m_filterRows << FilterEntry{settingsNorm(title + " " + desc), row, sep, m_curCard};
    return d;
}

void SettingsPage::applySettingsFilter(const QString& query) {
    const QString q = settingsNorm(query);
    QList<QFrame*> visibleCards;
    for (const FilterEntry& e : std::as_const(m_filterRows)) {
        const bool show = q.isEmpty() || e.hay.contains(q);
        if (e.row) e.row->setVisible(show);
        if (e.sep) e.sep->setVisible(show);
        if (show && e.card && !visibleCards.contains(e.card)) visibleCards << e.card;
    }
    for (QFrame* card : std::as_const(m_filterCards))
        card->setVisible(q.isEmpty() || visibleCards.contains(card));
}

void SettingsPage::sync(const SettingsState& s) {
    m_syncing = true;
    m_theme->setCurrent(s.themeMode, false);
    m_auto->setChecked(s.autoStart);
    m_anim->setChecked(s.animations);
    m_min->setChecked(s.minimizeOnOpen);
    m_clip->setChecked(s.useClipboard);
    if (m_intBrowser) m_intBrowser->setChecked(s.internalBrowser);
    if (m_autoArchive) m_autoArchive->setChecked(s.autoArchive);
    m_mica->setChecked(s.mica && s.micaSupported);
    m_mica->setEnabled(s.micaSupported);
    if (!s.micaSupported) m_micaDesc->setText("فقط روی ویندوز، وقتی والپیپر تصویری داری در دسترسه");
    m_tray->setChecked(s.closeToTray);
    m_check->setChecked(s.linkCheck);
    m_autoUpdate->setChecked(s.autoUpdate);
    m_quickKey->setKeySequence(s.quickAddKey);
    m_paletteKey->setKeySequence(s.paletteKey);
    m_quickKey->setEnabled(s.hotkeysSupported);
    m_paletteKey->setEnabled(s.hotkeysSupported);
    if (m_stats) m_stats->setText(QString("%1 لینک ذخیره شده  ·  %2 سنجاق‌شده").arg(s.total).arg(s.pinned));
    if (m_about && !s.appVersion.isEmpty())
        m_about->setText(QString("LinkVault %1  ·  ساخته شده با C++ و Qt 6").arg(s.appVersion));
    if (m_webdavUrl) m_webdavUrl->setText(s.webdavUrl);
    if (m_webdavUser) m_webdavUser->setText(s.webdavUser);
    if (m_webdavPass) m_webdavPass->setText(s.webdavPass);
    if (m_webdavStatus) m_webdavStatus->setText(
        s.webdavUrl.isEmpty() ? QString("خالی بذار تا WebDAV خاموش بمونه و سینک پوشه‌ای کار کنه")
                              : QString("فعاله: %1").arg(s.webdavUrl));
    if (m_accentBtns.size() > s.accent && s.accent >= 0) m_accentBtns[s.accent]->setChecked(true);
    if (m_bgSchemeCombo) m_bgSchemeCombo->setCurrentIndex(s.bgScheme);
    if (m_radiusSeg) m_radiusSeg->setCurrent(s.radius, false);
    if (m_aiKey) m_aiKey->setText(s.aiApiKey);
    if (m_aiBase) m_aiBase->setText(s.aiApiBase);
    if (m_aiModelCombo) {
        if (!s.aiApiModel.isEmpty() && m_aiModelCombo->findText(s.aiApiModel) < 0)
            m_aiModelCombo->addItem(s.aiApiModel);
        m_aiModelCombo->setCurrentText(s.aiApiModel);
    }
    if (m_aiPreset) {
        int preset = 5;                                     // custom
        const QString b = s.aiApiBase;
        if (b.contains(QStringLiteral("openrouter"))) preset = 1;
        else if (b.contains(QStringLiteral("groq"))) preset = 2;
        else if (b.contains(QStringLiteral("deepseek"))) preset = 3;
        else if (b.contains(QStringLiteral("localhost")) || b.contains(QStringLiteral("127.0.0.1"))) preset = 4;
        else if (b.contains(QStringLiteral("openai.com"))) preset = 0;
        m_aiPreset->setCurrentIndex(preset);
    }
    setLinkStatus(s.linkStatus);
    setUpdateStatus(s.updateStatus);
    setSyncStatus(s.syncFolder, s.syncStatus);
    m_syncing = false;
}

void SettingsPage::setHotkeyError(int which, const QString& error) {
    QLabel* d = which == 1 ? m_quickDesc : m_paletteDesc;
    if (!d) return;
    d->setObjectName(error.isEmpty() ? "muted" : "error");
    d->setText(error.isEmpty() ? QString::fromUtf8(which == 1 ? kQuickDesc : kPaletteDesc) : error);
    d->style()->unpolish(d);
    d->style()->polish(d);
}

void SettingsPage::setLinkStatus(const QString& text) {
    if (m_linkStatus) m_linkStatus->setText(text.isEmpty() ? QString("همه‌ی لینک‌ها رو همین الان چک کن") : text);
}

void SettingsPage::setUpdateStatus(const QString& text) {
    if (m_updateStatus) m_updateStatus->setText(text.isEmpty() ? QString("هنوز بررسی نشده") : text);
}

void SettingsPage::setAiStatus(const QString& text, bool error) {
    if (!m_aiStatus) return;
    m_aiStatus->setObjectName(error ? "error" : "muted");
    m_aiStatus->setText(text);
    m_aiStatus->style()->unpolish(m_aiStatus);
    m_aiStatus->style()->polish(m_aiStatus);
}

void SettingsPage::setAiModels(const QStringList& models) {
    if (!m_aiModelCombo) return;
    const QString current = m_aiModelCombo->currentText();
    m_aiModelCombo->clear();
    m_aiModelCombo->addItems(models);
    if (!current.isEmpty() && m_aiModelCombo->findText(current) < 0) m_aiModelCombo->addItem(current);
    m_aiModelCombo->setCurrentText(current.isEmpty()
        ? m_aiModelCombo->itemText(0) : current);
    if (!m_syncing && m_aiKey && m_aiBase)
        emit aiSettingsChanged(m_aiKey->text().trimmed(), m_aiBase->text().trimmed(),
                               m_aiModelCombo->currentText().trimmed());
}

void SettingsPage::setSyncStatus(const QString& folder, const QString& status) {
    const bool on = !folder.isEmpty();
    m_syncOff->setVisible(on);
    m_syncNow->setVisible(on);
    m_syncChoose->setText(on ? "📁  تغییر پوشه" : "📁  انتخاب پوشه");
    if (on) m_syncDesc->setText(QString("%1\n%2").arg(folder, status));
    else if (!status.isEmpty()) m_syncDesc->setText("سینک پوشه‌ای خاموشه، WebDAV وصله:\n" + status);
    else m_syncDesc->setText("یه پوشه داخل OneDrive / Google Drive / Dropbox انتخاب کن تا لینک‌ها روی همه‌ی سیستم‌هات یکی باشن");
}
