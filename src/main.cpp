#include <QByteArray>
#include <QFileInfo>
#include <QGuiApplication>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickImageProvider>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>
#include <syslog.h>
#include <time.h>
#include <stdio.h>

#include "MapsBackend.h"
#include "leopard/LafCore.hpp"
#include "leopard/LafMessage.hpp"
#include "leopard/Window.hpp"

namespace {

constexpr unsigned int kDefaultSurfaceId = 1508000;

leopard::Window *window = 0;
QQmlApplicationEngine *qmlEngine = 0;
unsigned long long lastRequestId = 0;
bool benchmarkFramePending = false;
qint64 benchmarkShowMonoMs = 0;
bool benchmarkProbeInstalled = false;

qint64 benchmarkMonoMs()
{
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<qint64>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

void benchmarkLog(const char *event, qint64 delta = -1)
{
    const qint64 now = benchmarkMonoMs();
    FILE *file = fopen("/tmp/com.projectbavn.maps.benchmark.log", "a");
    if (file) {
        fprintf(file, "MEDIANAV_BENCH app=com.projectbavn.maps mono_ms=%lld event=%s delta_ms=%lld\n",
                static_cast<long long>(now), event, static_cast<long long>(delta));
        fclose(file);
    }
    syslog(LOG_INFO, "MEDIANAV_BENCH app=com.projectbavn.maps mono_ms=%lld event=%s delta_ms=%lld",
           static_cast<long long>(now), event, static_cast<long long>(delta));
    fprintf(stderr, "MEDIANAV_BENCH app=com.projectbavn.maps mono_ms=%lld event=%s delta_ms=%lld\n",
            static_cast<long long>(now), event, static_cast<long long>(delta));
    fflush(stderr);
}

void installFirstFrameProbe(QObject *obj)
{
    if (benchmarkProbeInstalled)
        return;
    QQuickWindow *qw = qobject_cast<QQuickWindow *>(obj);
    if (!qw)
        return;
    benchmarkProbeInstalled = true;
    QObject::connect(qw, &QQuickWindow::frameSwapped, qw, []() {
        if (!benchmarkFramePending)
            return;
        benchmarkFramePending = false;
        const qint64 now = benchmarkMonoMs();
        benchmarkLog("first_frame", now - benchmarkShowMonoMs);
    });
    QObject::connect(qw, &QQuickWindow::visibleChanged, qw, [qw]() {
        benchmarkLog(qw->isVisible() ? "window_visible" : "window_hidden");
    });
}

void armFirstFrameProbe()
{
    if (!qmlEngine)
        return;
    for (QObject *obj : qmlEngine->rootObjects()) {
        installFirstFrameProbe(obj);
    }
}

void setQuickWindowVisible(bool visible)
{
    if (!qmlEngine)
        return;
    for (QObject *obj : qmlEngine->rootObjects()) {
        if (QQuickWindow *qw = qobject_cast<QQuickWindow *>(obj)) {
            if (visible) {
                qw->show();
                // LAF's requestShow() owns the IVI layer/z-order. Calling
                // QWindow::raise() here causes a synchronous compositor
                // round-trip on QEMU and added ~350 ms to warm activation.
                benchmarkLog("quick_window_show_called");
            } else {
                qw->hide();
            }
        }
    }
}

void hideSurface(unsigned long long requestId)
{
    setQuickWindowVisible(false);
    if (window)
        window->requestHide(requestId ? requestId : lastRequestId);
}

} // namespace

class AppBridge : public QObject
{
    Q_OBJECT
public:
    explicit AppBridge(QObject *parent = 0) : QObject(parent) {}

    Q_INVOKABLE void returnToLauncher()
    {
        const QString targetApp = QStringLiteral("com.lge.bavn.homescreen");
        const QString dbusSend = QFileInfo::exists(QStringLiteral("/usr/bin/dbus-send"))
                                     ? QStringLiteral("/usr/bin/dbus-send")
                                     : QStringLiteral("dbus-send");
        QProcess::startDetached(
            dbusSend,
            QStringList()
                << QStringLiteral("--system")
                << QStringLiteral("--print-reply")
                << QStringLiteral("--dest=com.lge.AppManager")
                << QStringLiteral("/com/lge/AppManager")
                << QStringLiteral("com.lge.AppManager.launch")
                << QStringLiteral("string:") + targetApp
                << QStringLiteral("string:{\"windowType\":\"NORMAL\",\"visible\":true}"));
        QTimer::singleShot(150, []() {
            hideSurface(0);
        });
    }
};

namespace {

class MapsImageProvider : public QQuickImageProvider
{
public:
    explicit MapsImageProvider(MapsBackend *backend)
        : QQuickImageProvider(Image), m_backend(backend) {}

    QImage requestImage(const QString &, QSize *size, const QSize &) override
    {
        const QImage image = m_backend ? m_backend->mapImage() : QImage();
        if (size)
            *size = image.size();
        return image;
    }

private:
    QPointer<MapsBackend> m_backend;
};

AppBridge *bridge = 0;
MapsBackend *mapsBackend = 0;
bool initialized = false;
bool qmlLoaded = false;

void initApp()
{
    if (initialized)
        return;
    initialized = true;
    qputenv("QT_IVI_SURFACE_ID", QByteArray::number(kDefaultSurfaceId));
    bridge = new AppBridge;
    qmlEngine = new QQmlApplicationEngine;
    mapsBackend = new MapsBackend(qmlEngine);
    qmlEngine->addImageProvider(QStringLiteral("maps-view"), new MapsImageProvider(mapsBackend));
    qmlEngine->rootContext()->setContextProperty(QStringLiteral("AppBridge"), bridge);
    qmlEngine->rootContext()->setContextProperty(QStringLiteral("Maps"), mapsBackend);
    QObject::connect(qmlEngine, &QQmlApplicationEngine::objectCreated, qmlEngine,
                     [](QObject *obj, const QUrl &) { installFirstFrameProbe(obj); });
}

void showSurface(unsigned long long requestId, unsigned int screenId)
{
    benchmarkShowMonoMs = benchmarkMonoMs();
    benchmarkFramePending = true;
    benchmarkLog("surface_show_request");
    lastRequestId = requestId;
    if (!window) {
        window = new leopard::Window(kDefaultSurfaceId);
        window->setType("NORMAL");
        window->setScreen(screenId);
        window->setState(leopard::Window::NORMAL);
    }
    if (!window->requestShow(requestId))
        return;
    if (!qmlLoaded) {
        qmlLoaded = true;
        benchmarkLog("qml_load_begin");
        qmlEngine->load(QUrl(QStringLiteral("qrc:/qml/main.qml")));
        benchmarkLog("qml_load_end", benchmarkMonoMs() - benchmarkShowMonoMs);
        armFirstFrameProbe();
    } else {
        benchmarkLog("warm_window_show");
        setQuickWindowVisible(true);
    }
}

bool onInitialize(const leopard::LafMessage &message)
{
    benchmarkLog("laf_initialize");
    initApp();
    if (message.GetVisible())
        showSurface(message.GetRequestId(), message.GetScreenId());
    else
        hideSurface(message.GetRequestId());
    return true;
}

void onRelaunch(const leopard::LafMessage &message)
{
    benchmarkLog("laf_relaunch");
    initApp();
    if (message.GetVisible())
        showSurface(message.GetRequestId(), message.GetScreenId());
    else
        hideSurface(message.GetRequestId());
}

} // namespace

int main(int argc, char **argv)
{
    openlog("medianav-maps", LOG_PID, LOG_USER);
    QGuiApplication app(argc, argv, 0x050602);
    qRegisterMetaType<QQuickWindow *>("QQuickWindow*");

    leopard::LafCore *lafCore = new leopard::LafCore(argc, argv);
    lafCore->SetOnInitializeHandler(&onInitialize);
    lafCore->SetOnRelaunchHandler(&onRelaunch);

    QTimer::singleShot(2000, []() {
        if (!initialized) {
            initApp();
            showSurface(1, 0);
        }
    });

    return app.exec();
}

#include "main.moc"
