#pragma once

#include "HostTransport.h"

#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

// The one object QML talks to. Owns no network code itself: everything goes
// through a HostTransport so the backend can change underneath it.
class HostClient : public QObject {
  Q_OBJECT

  // unreachable | notoken | denied | ready | error
  Q_PROPERTY(QString state READ state NOTIFY stateChanged)
  Q_PROPERTY(QString message READ message NOTIFY stateChanged)
  Q_PROPERTY(QString endpoint READ endpoint CONSTANT)
  Q_PROPERTY(QVariantMap config READ config NOTIFY configChanged)
  Q_PROPERTY(QVariantList clients READ clients NOTIFY clientsChanged)
  Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)
  Q_PROPERTY(QString currentApp READ currentApp NOTIFY appsChanged)
  Q_PROPERTY(QStringList knownKeys READ knownKeys NOTIFY configChanged)
  Q_PROPERTY(QString logs READ logs NOTIFY logsChanged)
  Q_PROPERTY(bool followLogs READ followLogs WRITE setFollowLogs NOTIFY followLogsChanged)

public:
  explicit HostClient(HostTransport *transport, QObject *parent = nullptr);

  QString state() const { return m_state; }
  QString message() const { return m_message; }
  QString endpoint() const { return m_transport->describe(); }
  QVariantMap config() const { return m_config; }
  QStringList knownKeys() const { return m_knownKeys; }
  QVariantList clients() const { return m_clients; }
  QVariantList apps() const { return m_apps; }
  QString currentApp() const { return m_currentApp; }
  QString logs() const { return m_logs; }
  bool followLogs() const { return m_follow; }
  void setFollowLogs(bool on);

  Q_INVOKABLE void refresh();
  Q_INVOKABLE void saveConfig(const QVariantMap &changes);
  Q_INVOKABLE void unpair(const QString &uuid);
  Q_INVOKABLE void unpairAll();
  Q_INVOKABLE void disconnectClient(const QString &uuid);
  Q_INVOKABLE void submitPin(const QString &pin, const QString &name);
  Q_INVOKABLE void launchApp(const QString &uuid);
  Q_INVOKABLE void closeApp();
  Q_INVOKABLE void restartHost();
  Q_INVOKABLE void fetchLogs();

signals:
  void stateChanged();
  void configChanged();
  void clientsChanged();
  void appsChanged();
  void logsChanged();
  void followLogsChanged();
  void notice(const QString &text, bool ok);

private:
  void setState(const QString &s, const QString &msg = {});
  // Shared status handling: maps transport failure and 401 onto UI state and
  // returns true only when the reply is usable.
  bool accept(const HostReply &r);
  void post(const QString &path, const QVariantMap &body, const QString &okText);

  HostTransport *m_transport;
  QString m_state = QStringLiteral("unreachable");
  QString m_message = QStringLiteral("Connecting");
  QVariantMap m_config;
  // Every key the host's parser reads, set or not.
  QStringList m_knownKeys;
  QVariantList m_clients;
  QVariantList m_apps;
  QString m_currentApp;
  QString m_logs;
  bool m_follow = false;
  QTimer m_poll;
  QTimer m_logPoll;
};
