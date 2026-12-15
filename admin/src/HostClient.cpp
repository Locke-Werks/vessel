#include "HostClient.h"

#include <QJsonDocument>
#include <QJsonObject>

namespace {
  QByteArray toJson(const QVariantMap &m) {
    return QJsonDocument(QJsonObject::fromVariantMap(m)).toJson(QJsonDocument::Compact);
  }
  QVariantMap fromJson(const QByteArray &b) {
    return QJsonDocument::fromJson(b).object().toVariantMap();
  }
}  // namespace

HostClient::HostClient(HostTransport *transport, QObject *parent) : QObject(parent), m_transport(transport) {
  m_transport->setParent(this);
  // Status is cheap to fetch and the host has no push channel yet, so poll.
  m_poll.setInterval(5000);
  connect(&m_poll, &QTimer::timeout, this, &HostClient::refresh);
  m_poll.start();
  m_logPoll.setInterval(2000);
  connect(&m_logPoll, &QTimer::timeout, this, &HostClient::fetchLogs);
  QTimer::singleShot(0, this, &HostClient::refresh);
}

void HostClient::setState(const QString &s, const QString &msg) {
  if (s == m_state && msg == m_message) return;
  m_state = s;
  m_message = msg;
  emit stateChanged();
}

bool HostClient::accept(const HostReply &r) {
  if (!r.reachable) {
    setState(QStringLiteral("unreachable"), r.error);
    return false;
  }
  if (r.status == 401 || r.status == 307) {
    setState(QStringLiteral("login"), QStringLiteral("Sign in with the host's web credentials"));
    return false;
  }
  if (r.status < 200 || r.status >= 300) {
    setState(QStringLiteral("error"), QStringLiteral("Host returned HTTP %1").arg(r.status));
    return false;
  }
  if (m_state != QStringLiteral("ready")) setState(QStringLiteral("ready"));
  return true;
}

void HostClient::refresh() {
  m_transport->request("GET", "/api/config", {}, [this](const HostReply &r) {
    if (!accept(r)) return;
    m_config = fromJson(r.body);
    emit configChanged();

    m_transport->request("GET", "/api/clients/list", {}, [this](const HostReply &r) {
      if (!accept(r)) return;
      m_clients = fromJson(r.body).value("named_certs").toList();
      emit clientsChanged();
    });
    m_transport->request("GET", "/api/apps", {}, [this](const HostReply &r) {
      if (!accept(r)) return;
      const auto tree = fromJson(r.body);
      m_apps = tree.value("apps").toList();
      m_currentApp = tree.value("current_app").toString();
      emit appsChanged();
    });
  });
}

void HostClient::login(const QString &user, const QString &password) {
  const QVariantMap body {{"username", user}, {"password", password}};
  m_transport->request("POST", "/api/login", toJson(body), [this](const HostReply &r) {
    if (!r.reachable) return void(accept(r));
    if (r.status != 200) {
      setState(QStringLiteral("login"), QStringLiteral("Credentials rejected"));
      return;
    }
    setState(QStringLiteral("ready"));
    refresh();
  });
}

void HostClient::post(const QString &path, const QVariantMap &body, const QString &okText) {
  m_transport->request("POST", path, toJson(body), [this, okText](const HostReply &r) {
    if (!accept(r)) {
      emit notice(QStringLiteral("Request failed"), false);
      return;
    }
    const auto tree = fromJson(r.body);
    const bool ok = tree.value("status", true).toBool();
    emit notice(ok ? okText : tree.value("error", QStringLiteral("Host refused the request")).toString(), ok);
    refresh();
  });
}

void HostClient::saveConfig(const QVariantMap &changes) {
  // The host replaces the whole file on save, so send the full set with the
  // edits merged in, minus the read-only fields getConfig adds.
  QVariantMap full = m_config;
  for (auto it = changes.begin(); it != changes.end(); ++it) full.insert(it.key(), it.value());
  for (const char *k : {"status", "platform", "version", "vdisplayStatus"}) full.remove(k);
  post("/api/config", full, QStringLiteral("Configuration saved. Some settings apply after restart."));
}

void HostClient::unpair(const QString &uuid) { post("/api/clients/unpair", {{"uuid", uuid}}, QStringLiteral("Client unpaired")); }
void HostClient::unpairAll() { post("/api/clients/unpair-all", {}, QStringLiteral("All clients unpaired")); }
void HostClient::disconnectClient(const QString &uuid) { post("/api/clients/disconnect", {{"uuid", uuid}}, QStringLiteral("Client disconnected")); }
void HostClient::submitPin(const QString &pin, const QString &name) {
  post("/api/pin", {{"pin", pin}, {"name", name}}, QStringLiteral("Pairing PIN accepted"));
}
void HostClient::launchApp(const QString &uuid) { post("/api/apps/launch", {{"uuid", uuid}}, QStringLiteral("App launched")); }
void HostClient::closeApp() { post("/api/apps/close", {}, QStringLiteral("App closed")); }
void HostClient::restartHost() { post("/api/restart", {}, QStringLiteral("Host restarting")); }

void HostClient::fetchLogs() {
  m_transport->request("GET", "/api/logs", {}, [this](const HostReply &r) {
    if (!accept(r)) return;
    m_logs = QString::fromUtf8(r.body);
    emit logsChanged();
  });
}

void HostClient::setFollowLogs(bool on) {
  if (on == m_follow) return;
  m_follow = on;
  on ? m_logPoll.start() : m_logPoll.stop();
  if (on) fetchLogs();
  emit followLogsChanged();
}
