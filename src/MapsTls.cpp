#include <QtCore/qglobal.h>

// The SDK build headers disable SSL. The firmware QtNetwork exports these APIs.
#undef QT_NO_SSL

#include "MapsTls.h"

#include <QDebug>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslError>
#include <QUrl>
#include <syslog.h>

namespace {

QList<QSslCertificate> loadOsmAuthorities()
{
    auto certificates = QSslConfiguration::systemCaCertificates();
    QFile file(QStringLiteral(":/certificates/globalsign-r3.pem"));
    if (file.open(QIODevice::ReadOnly))
        certificates.append(QSslCertificate::fromData(file.readAll()));
    return certificates;
}

} // namespace

QNetworkRequest mapsHttpsRequest(const QUrl &url)
{
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
    request.setRawHeader("User-Agent", "MediaNavMaps/1.2.3 (+https://github.com/nikitacontreras/MediaNavSDK)");

    if (url.host() == QStringLiteral("tile.openstreetmap.org")) {
        static const auto authorities = loadOsmAuthorities();
        QSslConfiguration tls = request.sslConfiguration();
        tls.setCaCertificates(authorities);
        request.setSslConfiguration(tls);
    }

    return request;
}

void logMapsTlsErrors(QNetworkAccessManager &network)
{
    QObject::connect(&network, &QNetworkAccessManager::sslErrors, &network,
                     [](QNetworkReply *reply, const QList<QSslError> &errors) {
        const QString host = reply->url().host();
        for (const QSslError &error : errors) {
            syslog(LOG_WARNING, "Maps TLS %s: %s", qPrintable(host), qPrintable(error.errorString()));
            qWarning().noquote() << "Maps TLS" << host << error.errorString();
        }
    });
}
