#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointF>
#include <QProcess>
#include <QQueue>
#include <QSet>
#include <QSocketNotifier>
#include <QString>
#include <QTimer>

class QNetworkReply;

class MapsBackend : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString mapImageUrl READ mapImageUrl NOTIFY mapChanged)
    Q_PROPERTY(double lat READ lat NOTIFY gpsChanged)
    Q_PROPERTY(double lon READ lon NOTIFY gpsChanged)
    Q_PROPERTY(double speedKmh READ speedKmh NOTIFY gpsChanged)
    Q_PROPERTY(double heading READ heading NOTIFY gpsChanged)
    Q_PROPERTY(int zoom READ zoom NOTIFY mapChanged)
    Q_PROPERTY(bool followGps READ followGps NOTIFY mapChanged)
    Q_PROPERTY(bool hasFix READ hasFix NOTIFY gpsChanged)
    Q_PROPERTY(bool darkStyle READ darkStyle NOTIFY mapChanged)
    Q_PROPERTY(QString gpsSource READ gpsSource NOTIFY gpsChanged)
    Q_PROPERTY(QString coordsText READ coordsText NOTIFY gpsChanged)
    Q_PROPERTY(QString headingText READ headingText NOTIFY gpsChanged)

public:
    explicit MapsBackend(QObject *parent = nullptr);
    ~MapsBackend() override;

    QString mapImageUrl() const;
    QImage mapImage() const { return m_mapImage; }
    double lat() const { return m_gpsLat; }
    double lon() const { return m_gpsLon; }
    double speedKmh() const { return m_speedKmh; }
    double heading() const { return m_headingDeg; }
    int zoom() const { return m_zoom; }
    bool followGps() const { return m_followGps; }
    bool hasFix() const { return m_hasFix; }
    bool darkStyle() const { return m_darkStyle; }
    QString gpsSource() const { return m_gpsSource; }
    QString coordsText() const;
    QString headingText() const;

    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void recenter();
    Q_INVOKABLE void panBy(double dx, double dy);
    Q_INVOKABLE void toggleStyle();

signals:
    void mapChanged();
    void gpsChanged();

private:
    struct TileKey {
        int z;
        int x;
        int y;
        bool dark;

        QString cacheId() const;
    };

    void startGpsMonitor();
    void startSerialNmea();
    void readSerialNmea();
    void processDbusChunk(const QByteArray &chunk);
    void parseNmeaLine(const QByteArray &line, const QString &source);
    void applyFix(double lat, double lon, double speedKmh, double headingDeg, const QString &source);
    void pollMockFile();
    void requestTile(const TileKey &key);
    void pumpTileQueue();
    void renderMap();
    void trimMemoryCache();

    double m_gpsLat = 3.4516;
    double m_gpsLon = -76.5320;
    double m_centerLat = 3.4516;
    double m_centerLon = -76.5320;
    double m_speedKmh = 0.0;
    double m_headingDeg = 0.0;
    int m_zoom = 15;
    bool m_followGps = true;
    bool m_hasFix = false;
    bool m_hasDbusFix = false;
    bool m_darkStyle = true;
    QString m_gpsSource = QStringLiteral("Buscando GPS…");

    QList<QPointF> m_trail; // x = lon, y = lat
    QImage m_mapImage;
    unsigned int m_frameNumber = 0;

    QHash<QString, QImage> m_tileCache;
    QList<QString> m_cacheOrder;
    QQueue<TileKey> m_tileQueue;
    QSet<QString> m_pendingTiles;
    int m_activeDownloads = 0;
    QNetworkAccessManager m_network;

    QProcess m_dbusMonitor;
    QByteArray m_dbusBuffer;
    bool m_expectBearingDouble = false;
    bool m_inByteArray = false;
    QByteArray m_byteArrayAccum;

    int m_serialFd = -1;
    QSocketNotifier *m_serialNotifier = nullptr;
    QByteArray m_serialBuffer;
    QTimer m_serialPollTimer;

    QTimer m_mockTimer;
    QTimer m_serialFallbackTimer;
};
