#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

#include <functional>

// Request/response seam between the admin UI and the host. The first backend
// speaks the host's existing HTTPS config API; a named-pipe JSON-RPC backend is
// meant to replace it without HostClient or the QML changing. Paths are the
// HTTPS API paths for now; a pipe backend maps them to RPC method names.
struct HostReply {
  int status = 0;          // HTTP-style status, 0 when the transport failed
  QByteArray body;
  QString error;           // transport-level failure text, empty on success
  bool reachable = true;   // false when nothing answered at all
  bool noToken = false;    // the local admin token could not be read; nothing was sent
};

class HostTransport : public QObject {
  Q_OBJECT
public:
  using Callback = std::function<void(const HostReply &)>;
  using QObject::QObject;
  ~HostTransport() override = default;

  virtual void request(const QString &method, const QString &path, const QByteArray &jsonBody, Callback cb) = 0;
  virtual QString describe() const = 0;
};
