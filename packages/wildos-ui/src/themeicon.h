#pragma once

#include <QIcon>
#include <QImage>
#include <QMutex>
#include <QQuickPaintedItem>
#include <QQmlEngine>
#include <QTimer>
#include <QVariant>

// An icon from the icon theme (app icons, mime types) by name or path. The
// apps each registered their own image provider for this and the plasmoids
// used Kirigami.Icon; a painted item works in every one of those hosts.
//
// `source` takes what models hand over instead of a name: a QIcon (Plasma's
// app and file models), a picture, a path or URL. With `trim` on, the
// icon's own transparent margin is measured once and cut away, so icons
// drawn with generous padding and icons drawn edge to edge come out the
// same size; `contentScale` then leaves the share of the box the design's
// own icons leave (40 of 48 for the app icon grid).
//
// The icon is drawn into a picture on the GUI thread and paint() only copies
// that picture. Qt binds a theme icon to the icon loader of the thread that
// first draws it after a theme change, and under Plasma that loader is
// per thread: drawn on a window's render thread, the icon was bound to that
// thread's loader and came out empty, for every item in plasmashell showing
// that icon, once the thread ended (a closed popup gives its render thread
// up after half a minute).
//
// An icon that draws as nothing at all, or a name whose lookup comes back
// empty, is read again from its own file, so it never stays blank.
class ThemeIcon : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QString name READ name WRITE setName NOTIFY nameChanged)
    Q_PROPERTY(QString fallback READ fallback WRITE setFallback NOTIFY nameChanged)
    Q_PROPERTY(QVariant source READ source WRITE setSource NOTIFY nameChanged)
    Q_PROPERTY(bool valid READ valid NOTIFY nameChanged)
    Q_PROPERTY(bool trim READ trim WRITE setTrim NOTIFY trimChanged)
    Q_PROPERTY(qreal contentScale READ contentScale WRITE setContentScale NOTIFY trimChanged)

public:
    explicit ThemeIcon(QQuickItem *parent = nullptr);

    QString name() const { return m_name; }
    void setName(const QString &name);
    QString fallback() const { return m_fallback; }
    void setFallback(const QString &fallback);
    QVariant source() const { return m_source; }
    void setSource(const QVariant &source);
    bool valid() const { return !m_icon.isNull(); }
    bool trim() const { return m_trim; }
    void setTrim(bool trim);
    qreal contentScale() const { return m_contentScale; }
    void setContentScale(qreal scale);

    void paint(QPainter *painter) override;
    // Draws the icon again at the next frame.
    void refresh();
    // Draws it now, ahead of a window that is built but not shown yet.
    void drawAhead();

protected:
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void updatePolish() override;

Q_SIGNALS:
    void nameChanged();
    void trimChanged();

private:
    void resolve();
    QIcon iconFor(const QString &source) const;
    QRectF visibleBounds(bool *blank);
    void afterPaint(bool blank);
    void reload();
    void reloadSoon();
    bool onScreen() const;
    QString directFile() const;
    QImage render(qreal dpr, bool *blank);
    // The icon as last read from its file directly, once the loader's own
    // read came back blank.
    const QIcon &shown() const { return m_direct.isNull() ? m_icon : m_direct; }

    QString m_name;
    QString m_fallback = QStringLiteral("application-x-executable");
    QVariant m_source;
    QIcon m_icon;
    QIcon m_direct;
    QString m_key;
    bool m_trim = false;
    qreal m_contentScale = 1.0;
    bool m_blank = false;
    int m_retries = 0;
    QTimer m_retry;
    QMetaObject::Connection m_windowShown;
    // What paint() copies, in device pixels, made by updatePolish().
    QImage m_frame;
    qreal m_frameDpr = 1.0;
    // The item size m_frame was drawn ahead for, empty when it was not or
    // the icon has changed since.
    QSizeF m_aheadSize;
    QString m_aheadLook;
    bool m_aheadAsked = false;
    QMutex m_frameLock;
};
