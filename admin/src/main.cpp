#include "HostClient.h"
#include "HttpsTransport.h"

#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QSettings>
#include <QTimer>

int main(int argc, char *argv[]) {
  QGuiApplication app(argc, argv);
  app.setOrganizationName("Locke Werks");
  app.setApplicationName("Vessel Admin");
  app.setWindowIcon(QIcon(":/assets/vessel-admin.ico"));

  // Host defaults: base port 47989, config API at base+1, credentials in
  // %ProgramData%/Vessel/config/credentials. Overridable for non-default installs.
  QSettings s;
  const QString defaultCert =
    QDir::fromNativeSeparators(qEnvironmentVariable("ProgramData", "C:/ProgramData")) + "/Vessel/config/credentials/cacert.pem";
  const QUrl base(qEnvironmentVariable("VESSEL_ADMIN_URL", s.value("host/url", "https://localhost:47990").toString()));
  const QString cert = qEnvironmentVariable("VESSEL_ADMIN_CERT", s.value("host/cert", defaultCert).toString());
  // Written by the host at every start, readable by the console user only.
  const QString defaultToken =
    QDir::fromNativeSeparators(qEnvironmentVariable("ProgramData", "C:/ProgramData")) + "/Vessel/admin.token";
  const QString token = qEnvironmentVariable("VESSEL_ADMIN_TOKEN_FILE", defaultToken);

  auto *client = new HostClient(new HttpsTransport(base, cert, token), &app);

  QQmlApplicationEngine engine;
  engine.rootContext()->setContextProperty("host", client);
  QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
                   Qt::QueuedConnection);
  engine.loadFromModule("VesselAdmin", "Main");

  // Layout checks without a desktop capture: the window renders offscreen of
  // anything stacked above it, so grab its own framebuffer.
  if (const QString shot = qEnvironmentVariable("VESSEL_ADMIN_SNAPSHOT"); !shot.isEmpty()) {
    QTimer::singleShot(3000, &app, [&engine, shot] {
      if (auto *w = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0))) w->grabWindow().save(shot);
    });
  }
  return app.exec();
}
