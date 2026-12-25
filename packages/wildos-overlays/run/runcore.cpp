#include "runcore.h"
#include "runapp.h"

#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>

RunCore::RunCore(QObject *parent)
    : QObject(parent)
    , m_app(new RunApp(this))
{
}

RunCore::~RunCore()
{
    // The window goes before the object its bindings read.
    delete m_root;
    delete m_context;
}

bool RunCore::load(QQmlEngine *engine)
{
    // Its own context, so RunApp means this box even in an engine other
    // parts share.
    m_context = new QQmlContext(engine->rootContext());
    m_context->setContextProperty(QStringLiteral("RunApp"), m_app);
    // Inside wildos-session, the host shows this part's window under its
    // own app id by this name.
    m_context->setContextProperty(QStringLiteral("wildosPart"), QStringLiteral("rundialog"));
    QQmlComponent component(engine);
    component.loadFromModule("WildOS.Run", "RunWindow");
    m_root = component.create(m_context);
    if (!m_root) {
        qWarning().noquote() << component.errorString();
        return false;
    }
    return true;
}
