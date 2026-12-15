#include "HttpsTransport.h"

#include <QFile>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSslError>

HttpsTransport::HttpsTransport(const QUrl &base, const QString &pinnedCertPath, const QString &tokenPath, QObject *parent)
    : HostTransport(parent), m_base(base), m_certPath(pinnedCertPath), m_tokenPath(tokenPath) {
  QFile f(pinnedCertPath);
  if (f.open(QIODevice::ReadOnly)) {
    const auto certs = QSslCertificate::fromData(f.readAll(), QSsl::Pem);
    if (!certs.isEmpty()) m_pin = certs.first();
  }
  m_nam.setTransferTimeout(5000);
}

QString HttpsTransport::describe() const {
  return m_base.toString() + (hasPin() ? QStringLiteral(" (pinned)") : QStringLiteral(" (no pinned certificate)"));
}

void HttpsTransport::request(const QString &method, const QString &path, const QByteArray &jsonBody, Callback cb) {
  QUrl url = m_base;
  url.setPath(path);
  QNetworkRequest req(url);

  QFile tokenFile(m_tokenPath);
  QByteArray token;
  if (tokenFile.open(QIODevice::ReadOnly)) token = tokenFile.readAll().trimmed();
  if (token.isEmpty()) {
    HostReply r;
    r.noToken = true;
    r.error = tokenFile.exists() ? QStringLiteral("Cannot read %1").arg(m_tokenPath) : QStringLiteral("%1 does not exist").arg(m_tokenPath);
    QMetaObject::invokeMethod(this, [cb, r] { cb(r); }, Qt::QueuedConnection);
    return;
  }
  req.setRawHeader("Authorization", "Bearer " + token);
  if (!jsonBody.isNull()) req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

  QNetworkReply *reply = m_nam.sendCustomRequest(req, method.toLatin1(), jsonBody);

  const QSslCertificate pin = m_pin;
  connect(reply, &QNetworkReply::sslErrors, reply, [reply, pin](const QList<QSslError> &errors) {
    // Accept the chain only when the leaf is exactly the pinned certificate.
    // Every error raised is then a consequence of self-signing, not of a
    // mismatched peer, so ignoring that specific list is safe.
    if (!pin.isNull() && reply->sslConfiguration().peerCertificate() == pin) reply->ignoreSslErrors(errors);
  });

  connect(reply, &QNetworkReply::finished, this, [reply, cb]() {
    HostReply r;
    r.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    r.body = reply->readAll();
    if (reply->error() != QNetworkReply::NoError && r.status == 0) {
      r.error = reply->errorString();
      r.reachable = false;
    }
    reply->deleteLater();
    cb(r);
  });
}
