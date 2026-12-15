#pragma once

#include "HostTransport.h"

#include <QNetworkAccessManager>
#include <QSslCertificate>
#include <QUrl>

// HTTPS backend for the host's config API (host/src/confighttp.cpp).
// The host serves a self-signed certificate; it is trusted only when it is
// byte-identical to the one read from the host's credentials directory, so a
// different listener on the same port cannot impersonate the host.
//
// Requests authenticate with the host's local admin token (host/src/admin_token.cpp),
// read from tokenPath on every request so a host restart, which rotates the
// token, needs no action here.
class HttpsTransport : public HostTransport {
  Q_OBJECT
public:
  HttpsTransport(const QUrl &base, const QString &pinnedCertPath, const QString &tokenPath, QObject *parent = nullptr);

  void request(const QString &method, const QString &path, const QByteArray &jsonBody, Callback cb) override;
  QString describe() const override;
  bool hasPin() const { return !m_pin.isNull(); }

private:
  QNetworkAccessManager m_nam;
  QUrl m_base;
  QString m_certPath;
  QString m_tokenPath;
  QSslCertificate m_pin;
};
