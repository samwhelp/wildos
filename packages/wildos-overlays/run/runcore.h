#pragma once

#include <QObject>

class RunApp;
class QQmlContext;
class QQmlEngine;

// The Run box apart from the program around it, created in whatever engine
// it is given: wildos-rundialog runs it on its own, wildos-session loads it
// as a part beside the clipboard.
class Q_DECL_EXPORT RunCore : public QObject
{
    Q_OBJECT

public:
    explicit RunCore(QObject *parent = nullptr);
    ~RunCore() override;

    bool load(QQmlEngine *engine);
    RunApp *app() const { return m_app; }

private:
    RunApp *m_app;
    QQmlContext *m_context = nullptr;
    QObject *m_root = nullptr;
};
