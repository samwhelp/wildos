#include "runapp.h"
#include "runcore.h"

#include <KDBusService>

#include <QApplication>
#include <QQmlEngine>
#include <QQuickStyle>
#include <QQuickWindow>

// The Run box on its own. In a Wild OS session wildos-session runs it as a
// part and owns org.wildos.rundialog, so this hands Win+R to that one
// through KDBusService and ends.
int main(int argc, char *argv[])
{
    // KIO's launch jobs ask which app to use in widget dialogs.
    QApplication app(argc, argv);
    app.setOrganizationDomain(QStringLiteral("wildos.org"));
    app.setApplicationName(QStringLiteral("rundialog"));
    app.setApplicationDisplayName(QStringLiteral("Run"));
    app.setDesktopFileName(QStringLiteral("org.wildos.rundialog"));
    app.setQuitOnLastWindowClosed(false);
    app.setQuitLockEnabled(false);
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQuickWindow::setDefaultAlphaBuffer(true);

    KDBusService service(KDBusService::Unique);

    QQmlEngine engine;
    RunCore core;
    QObject::connect(&service, &KDBusService::activateRequested, core.app(), [&core](const QStringList &arguments, const QString &) {
        core.app()->handle(arguments.mid(1));
    });
    if (!core.load(&engine)) {
        return 1;
    }
    core.app()->handle(app.arguments().mid(1));
    return app.exec();
}
