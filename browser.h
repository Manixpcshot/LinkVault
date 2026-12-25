#pragma once
#include <QMainWindow>
#include <QUrl>
#include <QWebEnginePage>
#include <QWebEngineView>

class QLineEdit;

// Loads popups/target=_blank pages in the same view instead of new windows.
class BrowserView : public QWebEngineView {
    Q_OBJECT
public:
    explicit BrowserView(QWidget* parent = nullptr) : QWebEngineView(parent) {}
protected:
    QWebEngineView* createWindow(QWebEnginePage::WebWindowType) override { return this; }
};

// Simple built-in browser (v3.6): one reusable window with back/forward,
// reload and an address bar. Links open inside LinkVault instead of leaving
// the app; "open in the default browser" is one click away in the toolbar.
class InternalBrowser : public QMainWindow {
    Q_OBJECT
public:
    explicit InternalBrowser(QWidget* parent = nullptr);
    void openUrl(const QUrl& url);
    QUrl currentUrl() const { return m_view ? m_view->url() : QUrl(); }

private:
    BrowserView* m_view = nullptr;
    QLineEdit* m_addr = nullptr;
};
