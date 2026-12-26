#pragma once

#include <QPointer>
#include <QTimer>
#include <QWebEnginePage>
#include <functional>

// Qt 6.11's cookie store reports changes but doesn't enumerate restored cookies.
// Use Qt's in-process DevTools frontend on a disposable blank page belonging to
// the companion's own profile. Never attach to the login page or open a port.
class MusicSnapshot final : public QObject {
    QWebEnginePage *inspector;
    std::function<void(QVariant)> complete;

    void poll() {
        // runJavaScript cannot return a Promise. Poll the result in this private
        // page until Chromium has bound the blank target and answered the query.
        static const QString query = R"JS(
            (() => {
                if (location.protocol !== 'devtools:') return false;
                const state = window.audioOracleSnapshot ??= {};
                if (state.result !== undefined) return state.result;
                if (!state.pending) {
                    state.pending = true;
                    (async () => {
                        const sdk = await import(new URL('core/sdk/sdk.js', location.href).href);
                        const target = sdk.TargetManager.TargetManager.instance().primaryPageTarget();
                        if (!target) {
                            state.pending = false;
                            return;
                        }
                        const reply = await target.networkAgent().invoke_getCookies({
                            urls: ['https://music.youtube.com/']
                        });
                        state.result = reply.cookies ?? false;
                    })().catch(() => { state.result = false; });
                }
                return true;
            })()
        )JS";
        inspector->runJavaScript(query, [self = QPointer<MusicSnapshot>(this)](const QVariant &result) {
            if (!self) return;
            if (result.typeId() == QMetaType::Bool && result.toBool()) {
                QTimer::singleShot(100, self, &MusicSnapshot::poll);
            } else {
                self->complete(result);
            }
        });
    }

public:
    MusicSnapshot(QWebEngineProfile *profile, QObject *parent, std::function<void(QVariant)> done)
        : QObject(parent), complete(std::move(done)) {
        auto target = new QWebEnginePage(profile, this);
        inspector = new QWebEnginePage(profile, this);
        connect(inspector, &QWebEnginePage::loadFinished, this, [this](bool ok) {
            if (!ok || inspector->url().scheme() != "devtools") return complete({});
            poll();
        }, Qt::SingleShotConnection);
        target->load(QUrl("about:blank"));
        target->setDevToolsPage(inspector);
    }
};
