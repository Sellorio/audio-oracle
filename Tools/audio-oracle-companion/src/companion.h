#pragma once

#include "files.h"
#include "snapshot.h"
#include <QCloseEvent>
#include <QPointer>
#include <QTimer>
#include <QWebEngineCookieStore>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineScriptCollection>
#include <QWebEngineView>
#include <QWebEngineWebAuthUxRequest>
#include <functional>

inline const QUrl music("https://music.youtube.com/");
inline const QUrl login("https://accounts.google.com/ServiceLogin?service=youtube&continue=https%3A%2F%2Fmusic.youtube.com%2F");
inline const QUrl blank("about:blank");
inline constexpr int refreshMs = 30 * 60 * 1000;

class LoginWindow : public QWebEngineView {
public:
    explicit LoginWindow(QWebEngineProfile *profile) : QWebEngineView(profile) {
        // Hide passkey support before the site probes it. Some pages also
        // request a credential directly, without checking for support first.
        QWebEngineScript script;
        script.setName("Disable WebAuthn in Audio Oracle Companion");
        script.setInjectionPoint(QWebEngineScript::DocumentCreation);
        script.setWorldId(QWebEngineScript::MainWorld);
        script.setRunsOnSubFrames(true);
        script.setSourceCode(R"JS(
            (() => {
                delete window.PublicKeyCredential;
                if (!navigator.credentials) return;
                const api = Object.getPrototypeOf(navigator.credentials);
                for (const method of ['get', 'create']) {
                    const original = api[method];
                    api[method] = function(options) {
                        if (options?.publicKey) {
                            return Promise.reject(new DOMException(
                                'Passkeys are disabled in this app.', 'NotAllowedError'));
                        }
                        return Reflect.apply(original, this, arguments);
                    };
                }
            })();
        )JS");
        page()->scripts().insert(script);

        // Never leave a native authenticator prompt waiting for input.
        connect(page(), &QWebEnginePage::webAuthUxRequested, this,
                [](QWebEngineWebAuthUxRequest *request) { request->cancel(); });
    }

protected:
    // A regular WebEngine close can discard the in-progress sign-in page.
    // Let QWidget hide the window without closing the page itself.
    void closeEvent(QCloseEvent *event) override { event->accept(); }
};

inline bool allowed(const QUrl &url) {
    static const QStringList hosts{
        "music.youtube.com", "www.youtube.com", "accounts.youtube.com",
        "accounts.google.com", "consent.youtube.com", "consent.google.com"
    };
    return url == blank || (url.scheme() == "https" && url.port(443) == 443 &&
                            url.userInfo().isEmpty() && hosts.contains(url.host()));
}

class Companion : public QObject {
    QWebEngineView &view;
    const QString output;
    const std::function<void(QString, bool)> status;
    const std::function<void(QUrl)> navigate;
    const int interval;
    MusicSnapshot *snapshot = nullptr;
    QTimer timer;
    int generation = 0;
    bool manual = false;
    bool requestedLogin = false;
    bool idle = false;
    bool incomplete = false;

    void cancel() {
        ++generation;
        if (snapshot) {
            snapshot->deleteLater();
            snapshot = nullptr;
        }
        timer.stop();
        timer.disconnect(this);
    }

    void schedule(int ms, std::function<void()> action) {
        cancel();
        connect(&timer, &QTimer::timeout, this, std::move(action));
        timer.start(ms);
    }

    void present() {
        cancel();
        if (manual) return;
        manual = true;
        status("Refresh paused until you sign in", true);
        showLogin();
    }

    void rest(QString message, int delay) {
        idle = true;
        view.hide();
        status(message, false);
        schedule(delay, [this] { refresh(); });
        // Stop the page from rotating cookies between exports.
        navigate(blank);
    }

    void failure(const QString &message) {
        if (manual) {
            cancel();
            status(message + " · Use Refresh now to retry", true);
        } else {
            rest(message + " · Retrying in one minute", 60000);
        }
    }

    void exportSnapshot(int attempt) {
        schedule(15000, [this] { failure("Cookie snapshot timed out"); });
        snapshot = new MusicSnapshot(view.page()->profile(), this,
            [this, revision = generation, attempt](const QVariant &result) {
                if (revision != generation) return;
                MusicCookies cookies;
                if (!cookies.readSnapshot(result))
                    return failure("Could not read the browser cookie snapshot");
                if (!cookies.hasSession()) {
                    if (attempt < 3) {
                        schedule(1000, [this, attempt] { check(attempt + 1); });
                        return;
                    }
                    incomplete = true;
                    idle = true;
                    cancel();
                    view.hide();
                    status("Incomplete session. Sign in again to rebuild the export.", true);
                    navigate(blank);
                    return;
                }
                const auto error = cookies.save(output);
                if (!error.isEmpty()) return failure(error);
                rest("Saved at " + QTime::currentTime().toString("hh:mm:ss"), interval);
            });
    }

    void check(int attempt = 0) {
        // Only read the public signed-in flag on Music. Stale cookies do not
        // establish that the page has accepted the session.
        static const QString probe = R"JS(
            location.origin === 'https://music.youtube.com'
                ? (window.ytcfg?.get?.('LOGGED_IN') ?? window.ytcfg?.data_?.LOGGED_IN)
                : null
        )JS";
        view.page()->runJavaScript(probe, [this, attempt, revision = generation,
                                          guard = QPointer<Companion>(this)](const QVariant &value) {
            if (!guard || revision != generation) return;
            if (value.metaType().id() == QMetaType::Bool && value.toBool()) {
                manual = false;
                exportSnapshot(attempt);
            } else if (value.metaType().id() == QMetaType::Bool && !requestedLogin) {
                requestedLogin = true;
                present();
                navigate(login);
            } else {
                // Unknown page or a consent step. Observe without reloading it.
                if (!manual && attempt >= 5) present();
                schedule(2000, [this, attempt] { check(attempt + 1); });
            }
        });
    }

public:
    Companion(QWebEngineView &web, QString path, std::function<void(QString, bool)> report,
              std::function<void(QUrl)> load, int period = refreshMs)
        : view(web), output(std::move(path)), status(std::move(report)),
          navigate(std::move(load)), interval(period)
    {
        timer.setSingleShot(true);
        timer.setTimerType(Qt::PreciseTimer);

        connect(&view, &QWebEngineView::loadStarted, this, [this] {
            if (idle) return;
            cancel();
            if (!manual) schedule(60000, [this] { failure("Page timed out"); });
        });
        connect(&view, &QWebEngineView::loadFinished, this, [this](bool ok) {
            if (idle || view.url() == blank) return;
            if (!ok) return failure("Could not load page");
            if (view.url().host() == music.host()) {
                schedule(3000, [this] { check(); });
            } else {
                present();
            }
        });
        connect(&view, &QWebEngineView::renderProcessTerminated, this,
                [this] { if (!idle) failure("Web view stopped"); });
    }

    bool needsNewLogin() const { return incomplete; }

    void signInAgain() {
        if (!incomplete) return;
        view.page()->profile()->cookieStore()->deleteAllCookies();
        incomplete = idle = false;
        requestedLogin = true;
        present();
        navigate(login);
    }

    void showLogin() {
        if (!manual) return;
        if (view.isMinimized()) view.showNormal();
        else view.show();
        view.raise();
        view.activateWindow();
    }

    void refresh() {
        cancel();
        idle = manual = requestedLogin = incomplete = false;
        view.hide();
        status("Checking YouTube Music…", false);
        navigate(music);
    }
};
