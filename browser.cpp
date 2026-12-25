#include "browser.h"
#include "dialogs.h"      // parseUserUrl
#include <QAction>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWebEngineSettings>

InternalBrowser::InternalBrowser(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("مرورگر داخلی — LinkVault"));
    resize(1150, 780);

    auto* central = new QWidget(this);
    auto* lay = new QVBoxLayout(central);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    // toolbar: navigation + address bar, kept deliberately tiny
    auto* bar = new QWidget(central);
    bar->setObjectName("browserBar");
    auto* bh = new QHBoxLayout(bar);
    bh->setContentsMargins(8, 6, 8, 6);
    bh->setSpacing(6);

    m_view = new BrowserView(central);
    m_view->settings()->setAttribute(QWebEngineSettings::PluginsEnabled, true);

    auto navBtn = [&](const QString& text, const QString& tip, auto&& fn) {
        auto* b = new QPushButton(text, bar);
        b->setObjectName("iconBtn");
        b->setCursor(Qt::PointingHandCursor);
        b->setToolTip(tip);
        connect(b, &QPushButton::clicked, this, fn);
        bh->addWidget(b);
        return b;
    };
    navBtn(QStringLiteral("→"), QStringLiteral("برگشت"), [this] { m_view->back(); });
    navBtn(QStringLiteral("←"), QStringLiteral("جلو"), [this] { m_view->forward(); });
    navBtn(QStringLiteral("⟳"), QStringLiteral("بازنشانی"), [this] { m_view->reload(); });

    m_addr = new QLineEdit(bar);
    m_addr->setPlaceholderText(QStringLiteral("آدرس سایت..."));
    m_addr->setLayoutDirection(Qt::LeftToRight);
    connect(m_addr, &QLineEdit::returnPressed, this, [this] {
        const QString text = m_addr->text().trimmed();
        if (!text.isEmpty()) m_view->load(parseUserUrl(text));
    });
    bh->addWidget(m_addr, 1);

    navBtn(QStringLiteral("🌐"), QStringLiteral("باز کردن در مرورگر پیش‌فرض ویندوز"), [this] {
        if (!m_view->url().isEmpty()) QDesktopServices::openUrl(m_view->url());
    });
    navBtn(QStringLiteral("⌂"), QStringLiteral("بستن"), [this] { hide(); });

    lay->addWidget(bar);
    lay->addWidget(m_view, 1);
    setCentralWidget(central);

    connect(m_view, &QWebEngineView::titleChanged, this, [this](const QString& title) {
        setWindowTitle(title.isEmpty() ? QStringLiteral("مرورگر داخلی — LinkVault")
                                        : title + QStringLiteral(" — LinkVault"));
    });
    connect(m_view, &QWebEngineView::urlChanged, this, [this](const QUrl& url) {
        if (!m_addr->hasFocus()) m_addr->setText(url.toString());
    });
    connect(m_view, &QWebEngineView::loadProgress, this, [this](int p) {
        statusBar()->showMessage(p >= 100 ? QString()
                                          : QStringLiteral("در حال بارگذاری... %1٪").arg(p));
    });
    connect(m_view, &QWebEngineView::loadFinished, this, [this](bool ok) {
        statusBar()->showMessage(ok ? QString() : QStringLiteral("این سایت باز نشد (اینترنت یا آدرس را چک کن)"), 4000);
    });
}

void InternalBrowser::openUrl(const QUrl& url) {
    if (url.isEmpty()) return;
    m_addr->setText(url.toString());
    m_view->load(url);
}
