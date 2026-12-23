#include "MapsBackend.h"
#include "MapsTls.h"
#include "HomebrewStorage.hpp"

#include <QFile>
#include <QFileInfo>
#include <QNetworkDiskCache>
#include <QNetworkReply>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QRegularExpression>
#include <QUrl>
#include <QtMath>
#include <cmath>
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>

namespace {

constexpr int kViewWidth = 732;
constexpr int kViewHeight = 432;
constexpr int kTileSize = 256;
constexpr int kMaxRamTiles = 64;
constexpr int kMaxConcurrentTiles = 6;
constexpr int kMaxTrailPoints = 60;

double clampLat(double lat)
{
    return qBound(-85.05112878, lat, 85.05112878);
}

QPointF latLonToWorldPx(double lat, double lon, int zoom)
{
    const double scale = kTileSize * std::pow(2.0, zoom);
    const double x = (lon + 180.0) / 360.0 * scale;
    const double latRad = qDegreesToRadians(clampLat(lat));
    const double y = (1.0 - std::log(std::tan(latRad) + 1.0 / std::cos(latRad)) / M_PI) * 0.5 * scale;
    return QPointF(x, y);
}

void worldPxToLatLon(double px, double py, int zoom, double &latOut, double &lonOut)
{
    const double scale = kTileSize * std::pow(2.0, zoom);
    lonOut = (px / scale) * 360.0 - 180.0;
    const double n = M_PI - (2.0 * M_PI * py) / scale;
    latOut = qRadiansToDegrees(std::atan(std::sinh(n)));
    latOut = clampLat(latOut);
}

double parseNmeaCoord(const QString &field, const QString &hemi)
{
    if (field.isEmpty() || hemi.isEmpty())
        return qQNaN();
    const int dot = field.indexOf(QLatin1Char('.'));
    if (dot < 3)
        return qQNaN();
    const int degDigits = dot - 2;
    bool ok1 = false;
    bool ok2 = false;
    const double deg = field.left(degDigits).toDouble(&ok1);
    const double mins = field.mid(degDigits).toDouble(&ok2);
    if (!ok1 || !ok2)
        return qQNaN();
    double val = deg + (mins / 60.0);
    if (hemi == QLatin1String("S") || hemi == QLatin1String("W"))
        val = -val;
    return val;
}

QString cardinalForHeading(double deg)
{
    static const char *const dirs[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    double norm = std::fmod(deg, 360.0);
    if (norm < 0.0)
        norm += 360.0;
    const int idx = static_cast<int>(std::floor((norm + 22.5) / 45.0)) % 8;
    return QString::fromLatin1(dirs[idx]);
}

QImage makeNightTile(const QImage &src)
{
    QImage img = src.convertToFormat(QImage::Format_RGB32);
    const int h = img.height();
    const int w = img.width();
    for (int y = 0; y < h; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const QRgb px = line[x];
            const int invR = 255 - qRed(px);
            const int invG = 255 - qGreen(px);
            const int invB = 255 - qBlue(px);
            const int r = qBound(11, static_cast<int>(invR * 0.72), 235);
            const int g = qBound(16, static_cast<int>(invG * 0.80), 240);
            const int b = qBound(23, static_cast<int>(invB * 0.92), 250);
            line[x] = qRgb(r, g, b);
        }
    }
    return img;
}

} // namespace

QString MapsBackend::TileKey::cacheId() const
{
    return QStringLiteral("%1/osm/%2/%3/%4")
        .arg(dark ? QStringLiteral("night") : QStringLiteral("day"))
        .arg(z)
        .arg(x)
        .arg(y);
}

MapsBackend::MapsBackend(QObject *parent)
    : QObject(parent)
{
    logMapsTlsErrors(m_network);
    auto *cache = new QNetworkDiskCache(&m_network);
    cache->setCacheDirectory(HomebrewStorage::resolveBaseDir()
                             + QStringLiteral("/com.projectbavn.maps/osm-tile-cache"));
    cache->setMaximumCacheSize(32 * 1024 * 1024);
    m_network.setCache(cache);

    m_mockTimer.setInterval(1000);
    connect(&m_mockTimer, &QTimer::timeout, this, &MapsBackend::pollMockFile);
    m_mockTimer.start();

    startGpsMonitor();

    if (!QFileInfo::exists(QStringLiteral("/dev/mxc_vpu"))) {
        startSerialNmea();
    } else {
        m_serialFallbackTimer.setSingleShot(true);
        m_serialFallbackTimer.setInterval(2000);
        connect(&m_serialFallbackTimer, &QTimer::timeout, this, [this]() {
            if (!m_hasDbusFix)
                startSerialNmea();
        });
        m_serialFallbackTimer.start();
    }

    renderMap();
}

MapsBackend::~MapsBackend()
{
    if (m_serialNotifier) {
        m_serialNotifier->setEnabled(false);
        delete m_serialNotifier;
        m_serialNotifier = nullptr;
    }
    if (m_serialFd >= 0) {
        ::close(m_serialFd);
        m_serialFd = -1;
    }
    if (m_dbusMonitor.state() != QProcess::NotRunning) {
        m_dbusMonitor.terminate();
        if (!m_dbusMonitor.waitForFinished(300))
            m_dbusMonitor.kill();
    }
}

QString MapsBackend::mapImageUrl() const
{
    return QStringLiteral("image://maps-view/%1").arg(m_frameNumber);
}

QString MapsBackend::coordsText() const
{
    return QStringLiteral("%1, %2")
        .arg(m_gpsLat, 0, 'f', 5)
        .arg(m_gpsLon, 0, 'f', 5);
}

QString MapsBackend::headingText() const
{
    double norm = std::fmod(m_headingDeg, 360.0);
    if (norm < 0.0)
        norm += 360.0;
    return QStringLiteral("%1 %2°")
        .arg(cardinalForHeading(norm))
        .arg(qRound(norm));
}

void MapsBackend::zoomIn()
{
    if (m_zoom >= 18)
        return;
    ++m_zoom;
    renderMap();
}

void MapsBackend::zoomOut()
{
    if (m_zoom <= 3)
        return;
    --m_zoom;
    renderMap();
}

void MapsBackend::recenter()
{
    m_followGps = true;
    m_centerLat = m_gpsLat;
    m_centerLon = m_gpsLon;
    renderMap();
}

void MapsBackend::panBy(double dx, double dy)
{
    if (qFuzzyIsNull(dx) && qFuzzyIsNull(dy))
        return;
    m_followGps = false;
    const QPointF centerPx = latLonToWorldPx(m_centerLat, m_centerLon, m_zoom);
    worldPxToLatLon(centerPx.x() - dx, centerPx.y() - dy, m_zoom, m_centerLat, m_centerLon);
    renderMap();
}

void MapsBackend::toggleStyle()
{
    m_darkStyle = !m_darkStyle;
    m_tileQueue.clear();
    renderMap();
}

void MapsBackend::startGpsMonitor()
{
    const QString dbusMon = QFileInfo::exists(QStringLiteral("/usr/bin/dbus-monitor"))
                                ? QStringLiteral("/usr/bin/dbus-monitor")
                                : QStringLiteral("dbus-monitor");
    connect(&m_dbusMonitor, &QProcess::readyReadStandardOutput, this, [this]() {
        processDbusChunk(m_dbusMonitor.readAllStandardOutput());
    });
    m_dbusMonitor.start(dbusMon, QStringList()
                                     << QStringLiteral("--system")
                                     << QStringLiteral("interface='com.lge.car.location.gpsdata'"));
}

void MapsBackend::startSerialNmea()
{
    if (m_serialFd >= 0)
        return;
    const bool isQemu = !QFileInfo::exists(QStringLiteral("/dev/mxc_vpu"));
    const char *candidates[] = {isQemu ? "/dev/ttymxc1" : "/dev/ttymxc2", "/dev/ttymxc2"};
    int fd = -1;
    for (const char *dev : candidates) {
        fd = ::open(dev, O_RDWR | O_NONBLOCK | O_NOCTTY);
        if (fd >= 0)
            break;
    }
    if (fd < 0)
        return;
    struct termios tty;
    if (::tcgetattr(fd, &tty) == 0) {
        ::cfmakeraw(&tty);
        ::cfsetispeed(&tty, B115200);
        ::cfsetospeed(&tty, B115200);
        tty.c_cflag |= (CLOCAL | CREAD);
        ::tcsetattr(fd, TCSANOW, &tty);
    }
    ::tcflush(fd, TCIFLUSH);
    m_serialFd = fd;
    m_serialNotifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(m_serialNotifier, &QSocketNotifier::activated, this, &MapsBackend::readSerialNmea);
    m_serialPollTimer.setInterval(200);
    connect(&m_serialPollTimer, &QTimer::timeout, this, &MapsBackend::readSerialNmea);
    m_serialPollTimer.start();
}

void MapsBackend::readSerialNmea()
{
    if (m_serialFd < 0)
        return;
    char buf[1024];
    for (;;) {
        const ssize_t n = ::read(m_serialFd, buf, sizeof(buf));
        if (n <= 0)
            break;
        m_serialBuffer.append(buf, static_cast<int>(n));
    }
    int nl = -1;
    while ((nl = m_serialBuffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_serialBuffer.left(nl).trimmed();
        m_serialBuffer.remove(0, nl + 1);
        if (!line.isEmpty() && (line.contains("$GP") || line.contains("$GN")))
            parseNmeaLine(line, QStringLiteral("GPS UART"));
    }
}

void MapsBackend::processDbusChunk(const QByteArray &chunk)
{
    m_dbusBuffer.append(chunk);
    int nl = -1;
    while ((nl = m_dbusBuffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_dbusBuffer.left(nl).trimmed();
        m_dbusBuffer.remove(0, nl + 1);
        if (line.isEmpty())
            continue;

        if (line.contains("member=NotifyGpsBearingChanged")) {
            m_expectBearingDouble = true;
            continue;
        }
        if (m_expectBearingDouble && line.startsWith("double ")) {
            m_expectBearingDouble = false;
            bool ok = false;
            const double bearing = QString::fromLatin1(line.mid(7)).trimmed().toDouble(&ok);
            if (ok && !std::isnan(bearing)) {
                m_headingDeg = bearing;
                emit gpsChanged();
                renderMap();
            }
            continue;
        }

        if (line.startsWith("array of bytes [")) {
            m_inByteArray = true;
            m_byteArrayAccum.clear();
            continue;
        }
        if (m_inByteArray) {
            if (line == "]") {
                m_inByteArray = false;
                if (!m_byteArrayAccum.isEmpty()) {
                    m_hasDbusFix = true;
                    parseNmeaLine(m_byteArrayAccum, QStringLiteral("GPS Real"));
                }
                m_byteArrayAccum.clear();
            } else {
                const QList<QByteArray> tokens = line.split(' ');
                for (const QByteArray &tok : tokens) {
                    if (tok.size() == 2) {
                        bool ok = false;
                        const int byteVal = tok.toInt(&ok, 16);
                        if (ok && byteVal >= 0 && byteVal <= 255)
                            m_byteArrayAccum.append(static_cast<char>(byteVal));
                    }
                }
            }
            continue;
        }

        if (line.contains("$GP") || line.contains("$GN")) {
            m_hasDbusFix = true;
            parseNmeaLine(line, QStringLiteral("GPS Real"));
        }
    }
}

void MapsBackend::parseNmeaLine(const QByteArray &raw, const QString &source)
{
    const int idx = raw.indexOf('$');
    if (idx < 0)
        return;
    const QString text = QString::fromLatin1(raw.mid(idx));
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("[\r\n]+")), QString::SkipEmptyParts);
    for (const QString &sentence : lines) {
        const int star = sentence.indexOf(QLatin1Char('*'));
        const QString clean = (star > 0) ? sentence.left(star) : sentence;
        const QStringList f = clean.split(QLatin1Char(','));
        if (f.isEmpty())
            continue;

        if ((f[0] == QLatin1String("$GPRMC") || f[0] == QLatin1String("$GNRMC")) && f.size() >= 9) {
            if (f[2] != QLatin1String("A"))
                continue;
            const double lat = parseNmeaCoord(f[3], f[4]);
            const double lon = parseNmeaCoord(f[5], f[6]);
            if (std::isnan(lat) || std::isnan(lon))
                continue;
            double speed = m_speedKmh;
            if (!f[7].isEmpty()) {
                bool ok = false;
                const double knots = f[7].toDouble(&ok);
                if (ok)
                    speed = knots * 1.852;
            }
            double heading = m_headingDeg;
            if (!f[8].isEmpty()) {
                bool ok = false;
                const double crs = f[8].toDouble(&ok);
                if (ok)
                    heading = crs;
            }
            applyFix(lat, lon, speed, heading, source);
        } else if ((f[0] == QLatin1String("$GPGGA") || f[0] == QLatin1String("$GNGGA")) && f.size() >= 7) {
            if (f[6].toInt() <= 0)
                continue;
            const double lat = parseNmeaCoord(f[2], f[3]);
            const double lon = parseNmeaCoord(f[4], f[5]);
            if (std::isnan(lat) || std::isnan(lon))
                continue;
            applyFix(lat, lon, m_speedKmh, m_headingDeg, source);
        }
    }
}

void MapsBackend::pollMockFile()
{
    QFile file(QStringLiteral("/tmp/gps_mock.txt"));
    if (!file.exists() || !file.open(QIODevice::ReadOnly | QIODevice::Text))
        return;
    const QString line = QString::fromUtf8(file.readAll()).trimmed();
    const QStringList parts = line.split(QLatin1Char(','));
    if (parts.size() < 2)
        return;
    bool ok1 = false, ok2 = false;
    const double lat = parts[0].trimmed().toDouble(&ok1);
    const double lon = parts[1].trimmed().toDouble(&ok2);
    if (!ok1 || !ok2)
        return;
    const double speed = (parts.size() >= 3) ? parts[2].trimmed().toDouble() : m_speedKmh;
    const double heading = (parts.size() >= 4) ? parts[3].trimmed().toDouble() : m_headingDeg;
    applyFix(lat, lon, speed, heading, QStringLiteral("GPS Mock"));
}

void MapsBackend::applyFix(double lat, double lon, double speedKmh, double headingDeg, const QString &source)
{
    m_hasFix = true;
    m_gpsLat = clampLat(lat);
    m_gpsLon = lon;
    m_speedKmh = speedKmh;
    m_headingDeg = headingDeg;
    m_gpsSource = source;

    if (m_trail.isEmpty() ||
        qAbs(m_trail.last().y() - m_gpsLat) > 0.00002 ||
        qAbs(m_trail.last().x() - m_gpsLon) > 0.00002) {
        m_trail.append(QPointF(m_gpsLon, m_gpsLat));
        if (m_trail.size() > kMaxTrailPoints)
            m_trail.removeFirst();
    }

    if (m_followGps) {
        m_centerLat = m_gpsLat;
        m_centerLon = m_gpsLon;
    }

    emit gpsChanged();
    renderMap();
}

void MapsBackend::requestTile(const TileKey &key)
{
    const QString id = key.cacheId();
    if (m_tileCache.contains(id) || m_pendingTiles.contains(id))
        return;

    const QString rel = QStringLiteral("osm/%1/%2/%3").arg(key.z).arg(key.x).arg(key.y);
    const QString resPath = QStringLiteral(":/tiles/%1.png").arg(rel);
    if (QFileInfo::exists(resPath)) {
        QImage raw(resPath);
        if (!raw.isNull()) {
            const QImage rendered = key.dark ? makeNightTile(raw) : raw;
            m_tileCache.insert(id, rendered);
            m_cacheOrder.append(id);
            trimMemoryCache();
            return;
        }
    }

    m_pendingTiles.insert(id);
    m_tileQueue.enqueue(key);
    pumpTileQueue();
}

void MapsBackend::pumpTileQueue()
{
    while (m_activeDownloads < kMaxConcurrentTiles && !m_tileQueue.isEmpty()) {
        const TileKey key = m_tileQueue.dequeue();
        const QString id = key.cacheId();
        if (m_tileCache.contains(id)) {
            m_pendingTiles.remove(id);
            continue;
        }

        const QString urlStr = QStringLiteral("https://tile.openstreetmap.org/%1/%2/%3.png")
                                   .arg(key.z)
                                   .arg(key.x)
                                   .arg(key.y);

        ++m_activeDownloads;
        QNetworkReply *reply = m_network.get(mapsHttpsRequest(QUrl(urlStr)));
        connect(reply, &QNetworkReply::finished, this, [this, reply, key, id]() {
            --m_activeDownloads;
            m_pendingTiles.remove(id);
            if (reply->error() == QNetworkReply::NoError &&
                reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200) {
                QImage raw;
                if (raw.loadFromData(reply->readAll(), "PNG") && raw.size() == QSize(kTileSize, kTileSize)) {
                    const QImage rendered = key.dark ? makeNightTile(raw) : raw;
                    m_tileCache.insert(id, rendered);
                    m_cacheOrder.append(id);
                    trimMemoryCache();
                    renderMap();
                }
            }
            reply->deleteLater();
            pumpTileQueue();
        });
    }
}

void MapsBackend::trimMemoryCache()
{
    while (m_cacheOrder.size() > kMaxRamTiles) {
        const QString oldest = m_cacheOrder.takeFirst();
        m_tileCache.remove(oldest);
    }
}

void MapsBackend::renderMap()
{
    QImage canvas(kViewWidth, kViewHeight, QImage::Format_RGB32);
    canvas.fill(m_darkStyle ? QColor(0x0b, 0x10, 0x17) : QColor(0xe6, 0xe9, 0xee));

    QPainter p(&canvas);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QPointF centerPx = latLonToWorldPx(m_centerLat, m_centerLon, m_zoom);
    const double topLeftX = centerPx.x() - (kViewWidth * 0.5);
    const double topLeftY = centerPx.y() - (kViewHeight * 0.5);

    const int maxTile = 1 << m_zoom;
    const int xStart = static_cast<int>(std::floor(topLeftX / kTileSize));
    const int xEnd = static_cast<int>(std::floor((topLeftX + kViewWidth) / kTileSize));
    const int yStart = qMax(0, static_cast<int>(std::floor(topLeftY / kTileSize)));
    const int yEnd = qMin(maxTile - 1, static_cast<int>(std::floor((topLeftY + kViewHeight) / kTileSize)));

    const QColor gridColor = m_darkStyle ? QColor(0x16, 0x21, 0x2e) : QColor(0xd2, 0xd8, 0xe0);

    for (int ty = yStart; ty <= yEnd; ++ty) {
        for (int tx = xStart; tx <= xEnd; ++tx) {
            const int wrappedX = ((tx % maxTile) + maxTile) % maxTile;
            const int drawX = qRound(tx * kTileSize - topLeftX);
            const int drawY = qRound(ty * kTileSize - topLeftY);

            TileKey key{m_zoom, wrappedX, ty, m_darkStyle};
            const QString id = key.cacheId();
            if (!m_tileCache.contains(id))
                requestTile(key);
            if (m_tileCache.contains(id)) {
                p.drawImage(drawX, drawY, m_tileCache.value(id));
            } else {
                p.setPen(gridColor);
                p.drawRect(drawX, drawY, kTileSize, kTileSize);
            }
        }
    }

    // Draw breadcrumb trail
    if (m_trail.size() >= 2) {
        QPainterPath path;
        for (int i = 0; i < m_trail.size(); ++i) {
            const QPointF ptPx = latLonToWorldPx(m_trail[i].y(), m_trail[i].x(), m_zoom);
            const QPointF screenPt(ptPx.x() - topLeftX, ptPx.y() - topLeftY);
            if (i == 0)
                path.moveTo(screenPt);
            else
                path.lineTo(screenPt);
        }
        p.setPen(QPen(QColor(86, 204, 242, 180), 4.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
    }

    // Draw GPS marker + directional heading cone
    const QPointF gpsWorld = latLonToWorldPx(m_gpsLat, m_gpsLon, m_zoom);
    const QPointF gpsScreen(gpsWorld.x() - topLeftX, gpsWorld.y() - topLeftY);

    p.save();
    p.translate(gpsScreen);
    p.setBrush(QColor(45, 156, 219, 55));
    p.setPen(QPen(QColor(86, 204, 242, 130), 1.5));
    p.drawEllipse(QPointF(0, 0), 22, 22);

    p.rotate(m_headingDeg);
    QPolygonF arrow;
    arrow << QPointF(0, -18) << QPointF(9, 4) << QPointF(0, 0) << QPointF(-9, 4);
    p.setBrush(QColor(0x56, 0xcc, 0xf2));
    p.setPen(QPen(Qt::white, 1.5));
    p.drawPolygon(arrow);
    p.restore();

    p.setBrush(QColor(0x2d, 0x9c, 0xdb));
    p.setPen(QPen(Qt::white, 2.5));
    p.drawEllipse(gpsScreen, 7, 7);

    p.end();
    m_mapImage = canvas;
    ++m_frameNumber;
    emit mapChanged();
}
