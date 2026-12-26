#include "../src/companion.h"
#include "../src/webresources.h"
#include "../src/window.h"
#include <QApplication>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <cassert>
#include <QThread>

static void waitFor(std::function<bool()> condition) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!condition()) {
        if (elapsed.elapsed() > 20000) qFatal("Timed out waiting for web view");
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 50);
        QThread::msleep(10);
    }
}

static QNetworkCookie fixture(QByteArray name, QByteArray value, bool persistent = true) {
    QNetworkCookie cookie(name, value);
    cookie.setDomain(".youtube.com");
    cookie.setSecure(true);
    cookie.setHttpOnly(true);
    cookie.setPath("/");
    if (persistent) cookie.setExpirationDate(QDateTime::currentDateTimeUtc().addDays(2));
    return cookie;
}

// Run each phase in a separate process against the same temporary Qt profile.
static void checkRestart(const QString &phase, const QString &path) {
    QWebEngineProfile profile("restart-test");
    LoginWindow view(&profile);
    auto store = profile.cookieStore();
    auto read = [&] {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    bool saved = false;
    Companion companion(view, path, [&](const QString &message, bool) {
        qInfo() << phase << message;
        saved = message.startsWith("Saved");
    }, [&](const QUrl &url) {
        if (url == blank) view.load(blank);
        else view.setHtml("<script>window.ytcfg={get:()=>true}</script>", url);
    });
    const auto previous = read();
    if (phase == "seed") {
        store->setCookie(fixture("SID", "static-a"), music);
        store->setCookie(fixture("SAPISID", "static-b"), music);
        store->setCookie(fixture("Session", "temporary", false), music);
        store->setCookie(fixture("Removed", "gone-next-time"), music);
        for (int i = 0; i < 20; ++i)
            store->setCookie(fixture("Stable" + QByteArray::number(i), "unchanged"), music);
        auto restricted = fixture("WrongPath", "excluded");
        restricted.setPath("/other");
        store->setCookie(restricted, music);
    } else if (phase == "restart") {
        assert(!QFile::exists(path));
        store->deleteCookie(fixture("Removed", "gone-next-time"), music);
    } else if (phase == "incomplete") {
        store->deleteCookie(fixture("SID", "static-a"), music);
    } else if (phase == "changed") {
        assert(previous.contains("external-edit"));
    }
    store->setCookie(fixture("Rotation", phase.toUtf8()), music);
    companion.refresh();
    waitFor([&] { return saved || companion.needsNewLogin(); });
    if (phase == "incomplete") {
        assert(!saved && read() == previous);
        waitFor([&] { return view.url() == blank && !view.page()->isLoading(); });
        companion.signInAgain();
        waitFor([&] { return view.isVisible() && view.url() == login && !view.page()->isLoading(); });
        store->setCookie(fixture("SID", "fresh-a"), music);
        store->setCookie(fixture("SAPISID", "fresh-b"), music);
        view.setHtml("<script>window.ytcfg={get:()=>true}</script>", music);
        waitFor([&] { return saved; });
        assert(read().contains("fresh-a") && !read().contains("static-a"));
    } else {
        const auto content = read();
        assert(saved && content.count("\tSID\tstatic-a\n") == 1);
        assert(content.count("\tSAPISID\tstatic-b\n") == 1);
        assert(content.count("\tunchanged\n") == 20);
        assert(!content.contains("external-edit") && !content.contains("excluded"));
        assert(content.count("\tRotation\t") == 1);
        assert(content.contains("\tRotation\t" + phase.toUtf8() + "\n"));
        assert(content.contains("temporary") == (phase == "seed"));
        assert(content.contains("gone-next-time") == (phase == "seed"));
    }
    qInfo() << "Profile test passed:" << phase;
}

static void checkPasskeys(LoginWindow &view) {
    auto prompt = QObject::connect(view.page(), &QWebEnginePage::webAuthUxRequested,
                                   [] { qFatal("Unexpected native WebAuthn request"); });
    // Run from the first script on a secure page, before any user interaction.
    view.setHtml(R"HTML(
        <script>
        (async () => {
            if (!isSecureContext || 'PublicKeyCredential' in window)
                throw Error('Unexpected passkey support');
            const challenge = new Uint8Array(32);
            for (const request of [
                () => navigator.credentials.get({publicKey: {challenge}}),
                () => navigator.credentials.get({publicKey: {challenge}, mediation: 'conditional'}),
                () => navigator.credentials.create({publicKey: {
                    challenge, rp: {name: 'Fixture'},
                    user: {id: new Uint8Array(16), name: 'test', displayName: 'Fixture'},
                    pubKeyCredParams: [{type: 'public-key', alg: -7}, {type: 'public-key', alg: -257}]
                }})
            ]) {
                const result = await request().then(() => 'accepted', error => error.name);
                if (result !== 'NotAllowedError') throw Error(result);
            }
            const password = await navigator.credentials.create({
                password: {id: 'fixture', password: 'synthetic'}
            });
            document.title = password.type;
        })().catch(error => { document.title = 'Failed: ' + error.message; });
        </script>
    )HTML", QUrl("https://example.test/"));
    waitFor([&] { return view.title() == "password" || view.title().startsWith("Failed"); });
    if (view.title() != "password") qFatal("%s", qPrintable(view.title()));
    QObject::disconnect(prompt);
    qInfo() << "Passkey requests blocked and password API available";
}

int main(int argc, char **argv) {
    QTemporaryDir dir;
    assert(dir.isValid());
    qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
    WebResources resources;
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    app.setApplicationName("audio-oracle-companion");
    app.setApplicationDisplayName("Audio Oracle Companion");
    app.setWindowIcon(QIcon(":/icon.png"));
    if (auto error = resources.prepare(); !error.isEmpty()) qFatal("%s", qPrintable(error));
    if (argc == 3) {
        checkRestart(argv[1], argv[2]);
        return 0;
    }
    assert(allowed(login) && allowed(music) && !allowed(QUrl("https://music.youtube.com.example/")));
    assert(refreshMs == 1800000);
    QFile config(dir.filePath("my config 100%.yml"));
    assert(config.open(QIODevice::WriteOnly));
    config.write("dataPath: './nested folder' # relative to YAML\n");
    config.close();
    const QString path = outputPath(config.fileName());
    assert(path == dir.filePath("nested folder/cookies-youtube.txt"));
    auto read = [&] {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return QByteArray();
        return file.readAll();
    };

    MusicCookies cookies;
    QNetworkCookie sample("example", "x\t\ny");
    sample.setDomain("music.youtube.com");
    sample.setExpirationDate(QDateTime::fromSecsSinceEpoch(2200000000));
    cookies.add(sample);
    assert(cookies.save(dir.filePath("format")).isEmpty());
    QFile format(dir.filePath("format"));
    assert(format.open(QIODevice::ReadOnly));
    assert(format.readAll().endsWith("music.youtube.com\tFALSE\t/\tFALSE\t2200000000\texample\txy\n"));
    assert(!MusicCookies().save(path).isEmpty());
    assert(!MusicCookies().readSnapshot(false));
    assert(!MusicCookies().readSnapshot(QVariantList{QVariantMap{}}));

    const QString entry = dir.filePath("autostart/audio-oracle-companion.desktop");
    const Startup startup(config.fileName());
    assert(!startup.atLogin() && !startup.inTray());
    {
        ControlWindow settings(config.fileName(), path, [] { return true; });
        assert(settings.isVisible());
        auto options = settings.findChildren<QCheckBox *>();
        assert(options.size() == 2);
        options.at(0)->click();
        assert(startup.atLogin() && !startup.inTray());
        QFile desktop(entry);
        assert(desktop.open(QIODevice::ReadOnly));
        const auto text = desktop.readAll();
        assert(text.contains("Exec=\"" + app.applicationFilePath().toUtf8() + "\" --config \""));
        assert(text.contains("/my config 100%%.yml\"\n"));
        options.at(1)->click();
        assert(startup.inTray());
        settings.close();
        assert(!settings.isVisible());
    }

    ControlWindow window(config.fileName(), path, [] { return true; });
    assert(!window.isVisible());
    auto options = window.findChildren<QCheckBox *>();
    assert(options.at(0)->isChecked() && options.at(1)->isChecked());
    auto tray = window.findChild<QSystemTrayIcon *>();
    assert(tray && tray->isVisible());
    auto actions = tray->contextMenu()->actions();
    assert(actions.size() == 2 && actions.first()->text() == "Open" && actions.last()->text() == "Exit");
    tray->activated(QSystemTrayIcon::Context);
    assert(!window.isVisible());
    tray->activated(QSystemTrayIcon::Trigger);
    assert(window.isVisible());
    window.showMinimized();
    actions.first()->trigger();
    assert(window.isVisible() && !window.isMinimized());
    options.at(0)->click();
    assert(!QFile::exists(entry) && startup.inTray());
    options.at(1)->click();
    assert(!startup.inTray());
    window.close();

    QWebEngineProfile profile;
    LoginWindow view(&profile);
    QObject::connect(&view, &QWebEngineView::renderProcessTerminated,
                     [] { qFatal("The sign-in page was discarded"); });
    checkPasskeys(view);
    bool signedIn = false;
    int visits = 0;
    auto load = [&](const QUrl &url) {
        if (url == music) {
            ++visits;
            const QString flag = signedIn ? "true" : "false";
            view.setHtml("<script>window.ytcfg={get:()=>" + flag + "}</script>", music);
        } else {
            view.setHtml("<p>Fixture</p>", url);
        }
    };
    Companion companion(view, path, [&](const QString &message, bool loginNeeded) {
        window.report(message, loginNeeded);
    }, load, 500);
    window.onRefresh([&] { companion.refresh(); });
    window.onSignIn([&] { companion.showLogin(); });
    auto set = [&](QByteArray value) {
        profile.cookieStore()->setCookie(fixture("Fixture", value, false), music);
    };
    auto signIn = [&] {
        signedIn = true;
        profile.cookieStore()->setCookie(fixture("SID", "demo-a"), music);
        profile.cookieStore()->setCookie(fixture("SAPISID", "demo-b"), music);
    };
    set("first");
    profile.cookieStore()->setCookie(QNetworkCookie("Excluded", "other"), login);
    companion.refresh();
    auto loginVisible = [&] { return view.isVisible() && view.url() == login; };
    waitFor(loginVisible);
    assert(!QFile::exists(path));
    assert(!window.isVisible());
    bool pageReady = false;
    view.page()->runJavaScript("document.body.dataset.test = 'in progress'",
                               [&](const QVariant &) { pageReady = true; });
    waitFor([&] { return pageReady; });
    view.close();
    assert(!view.isVisible());
    tray->activated(QSystemTrayIcon::Trigger);
    auto buttons = window.findChildren<QPushButton *>();
    for (auto button : buttons) {
        if (button->text() == "Resume sign-in") button->click();
    }
    assert(loginVisible());
    bool resumed = false;
    view.page()->runJavaScript("document.body.dataset.test", [&](const QVariant &value) {
        assert(value.toString() == "in progress");
        resumed = true;
    });
    waitFor([&] { return resumed; });
    window.close();

    signIn();
    load(music);
    waitFor([&] { return read().contains("first"); });
    assert(!view.isVisible());
    assert(read().startsWith("# Netscape HTTP Cookie File\n"));
    assert(read().contains(".youtube.com\tTRUE\t/\tTRUE\t0\tFixture\tfirst\n"));
    assert(!read().contains("Excluded"));
    assert(!(QFile::permissions(path) & (QFile::ReadGroup | QFile::ReadOther)));

    set("second");
    waitFor([&] { return read().contains("second"); });
    view.setWindowState(Qt::WindowMinimized);
    signedIn = false;
    waitFor(loginVisible);
    assert(!view.isMinimized() && !window.isVisible());
    const int paused = visits;
    QElapsedTimer elapsed;
    elapsed.start();
    waitFor([&] { return elapsed.elapsed() > 1100; });
    assert(visits == paused && read().contains("second"));

    signIn();
    set("third");
    load(music);
    waitFor([&] { return read().contains("third"); });
    assert(!view.isVisible());
    QTimer::singleShot(0, actions.last(), &QAction::trigger);
    QTimer::singleShot(2000, &app, [] { qFatal("Exit did not stop the app"); });
    assert(app.exec() == 0);
    qInfo() << "Native settings, tray and WebEngine tests passed";
}
