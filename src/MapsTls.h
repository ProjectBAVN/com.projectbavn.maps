#pragma once

class QNetworkAccessManager;
class QNetworkRequest;
class QUrl;

QNetworkRequest mapsHttpsRequest(const QUrl &url);
void logMapsTlsErrors(QNetworkAccessManager &network);
