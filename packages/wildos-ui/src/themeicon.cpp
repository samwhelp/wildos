#include "themeicon.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QPalette>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QQuickWindow>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QtMath>

#include <array>
#include <climits>
#include <dlfcn.h>
#include <utility>

namespace
{
// Visible bounds as a share of the icon's square, per icon. Measuring means
// drawing the icon once and reading its alpha, so it is done once per icon
// for the whole process, not once per item.
QHash<QString, QRectF> &boundsCache()
{
    static QHash<QString, QRectF> cache;
    return cache;
}

bool hasInk(const QImage &image)
{
    const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < argb.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(argb.constScanLine(y));
        for (int x = 0; x < argb.width(); ++x) {
            if (qAlpha(line[x]) > 0) {
                return true;
            }
        }
    }
    return false;
}

// What a theme's index.theme says: the themes it falls back to, and its
// icon folders with the size each holds (0 for scalable ones).
struct ThemeIndex {
    QStringList inherits;
    QList<QPair<QString, int>> folders;
};

ThemeIndex parseIndex(const QString &path)
{
    ThemeIndex index;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return index;
    }
    QStringList folders;
    QHash<QString, int> sizes;
    QHash<QString, bool> scalable;
    QString section;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.startsWith(QLatin1Char('['))) {
            section = line.mid(1, line.size() - 2);
            continue;
        }
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq < 0) {
            continue;
        }
        const QString key = line.left(eq).trimmed();
        const QString value = line.mid(eq + 1).trimmed();
        if (section == QLatin1String("Icon Theme")) {
            if (key == QLatin1String("Inherits")) {
                index.inherits = value.split(QLatin1Char(','), Qt::SkipEmptyParts);
            } else if (key == QLatin1String("Directories") || key == QLatin1String("ScaledDirectories")) {
                folders += value.split(QLatin1Char(','), Qt::SkipEmptyParts);
            }
        } else if (key == QLatin1String("Size")) {
            sizes[section] = value.toInt();
        } else if (key == QLatin1String("Type")) {
            scalable[section] = value == QLatin1String("Scalable");
        }
    }
    for (QString folder : std::as_const(folders)) {
        folder = folder.trimmed();
        index.folders.append({folder, scalable.value(folder) ? 0 : sizes.value(folder)});
    }
    return index;
}

// Read once and kept while the file is unchanged: a theme's index lists
// hundreds of folders, and a whole grid of icons can need it at once.
ThemeIndex readIndex(const QString &path)
{
    static QHash<QString, QPair<QDateTime, ThemeIndex>> cache;
    const QDateTime modified = QFileInfo(path).lastModified();
    const auto found = cache.constFind(path);
    if (found != cache.constEnd() && found->first == modified) {
        return found->second;
    }
    const ThemeIndex index = parseIndex(path);
    cache.insert(path, {modified, index});
    return index;
}

// What one theme folder under one base holds.
struct Folder {
    QString path;
    int rank;
    QSet<QString> files;
};

// The folders of a theme that exist under one base, with what is in them.
// Most of the hundreds a theme lists are missing from any one base, and one
// listing of a folder answers every icon looked for in it, so this is kept
// for a moment, long enough for a grid of icons retrying together to share
// one scan.
QList<Folder> presentFolders(const QString &root, const ThemeIndex &index)
{
    static QHash<QString, QPair<qint64, QList<Folder>>> cache;
    static QElapsedTimer clock;
    if (!clock.isValid()) {
        clock.start();
    }
    const auto found = cache.constFind(root);
    if (found != cache.constEnd() && clock.elapsed() - found->first < 2000) {
        return found->second;
    }
    QList<Folder> present;
    if (QFileInfo::exists(root)) {
        for (const auto &[name, size] : index.folders) {
            const QDir dir(root + QLatin1Char('/') + name);
            if (!dir.exists()) {
                continue;
            }
            const QStringList files = dir.entryList(QDir::Files);
            present.append({dir.path(), size == 0 ? INT_MAX : size, QSet<QString>(files.begin(), files.end())});
        }
    }
    cache.insert(root, {clock.elapsed(), present});
    return present;
}

// The file a theme icon name stands for, found on disk without asking the
// icon loader, so a read it got wrong earlier does not come back again. The
// current theme and the ones it falls back to are searched in order, then
// hicolor and the old pixmaps folder; within a theme a scalable file wins,
// then the largest picture.
QString themeFile(const QString &name)
{
    if (name.isEmpty() || name.contains(QLatin1Char('/'))) {
        return {};
    }
    QStringList bases = QIcon::themeSearchPaths();
    bases += QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("icons"), QStandardPaths::LocateDirectory);
    bases.removeDuplicates();
    // The current theme, the ones it falls back to as they are found, and
    // hicolor last, which every theme falls back to in the end.
    QStringList themes{QIcon::themeName().trimmed(), QStringLiteral("hicolor")};
    themes.removeAll(QString());
    for (int i = 0; i < themes.size() && i < 10; ++i) {
        const QString theme = themes[i];
        // A theme's folders are listed once, in its first index.theme, and
        // the same folders are then looked in under every base, the way a
        // user's own ~/.local/share/icons/hicolor needs no index of its own.
        ThemeIndex index;
        for (const QString &base : std::as_const(bases)) {
            const QString path = base + QLatin1Char('/') + theme + QStringLiteral("/index.theme");
            if (QFileInfo::exists(path)) {
                index = readIndex(path);
                break;
            }
        }
        for (const QString &inherited : std::as_const(index.inherits)) {
            if (!themes.contains(inherited.trimmed())) {
                themes.insert(themes.size() - 1, inherited.trimmed());
            }
        }
        QString best;
        int bestRank = -1;
        for (const QString &base : std::as_const(bases)) {
            for (const Folder &folder : presentFolders(base + QLatin1Char('/') + theme, index)) {
                if (folder.rank <= bestRank) {
                    continue;
                }
                for (const char *ext : {".svg", ".svgz", ".png"}) {
                    const QString file = name + QLatin1String(ext);
                    if (folder.files.contains(file)) {
                        best = folder.path + QLatin1Char('/') + file;
                        bestRank = folder.rank;
                        break;
                    }
                }
            }
        }
        if (!best.isEmpty()) {
            return best;
        }
    }
    for (const char *ext : {".svg", ".png", ".xpm"}) {
        const QString path = QStringLiteral("/usr/share/pixmaps/") + name + QLatin1String(ext);
        if (QFileInfo::exists(path)) {
            return path;
        }
    }
    return {};
}

// Under Plasma every theme icon is drawn by KIconLoader, which keeps what it
// read for each name and size, including a failed read. Starting it afresh
// drops every icon it holds in the process and has Plasma redraw them all,
// so it is only the last resort, for an icon whose file could not be found
// directly, and done at most once in ten seconds for every icon waiting on
// it, never while a pop-up is opening. It is looked up in the libraries
// already loaded rather than linked, because outside Plasma Qt's own loader
// is used, which keeps no failed reads.
class LoaderReset : public QObject
{
public:
    static LoaderReset &instance()
    {
        // Never destroyed: its timer must not outlive the application object.
        static auto *reset = new LoaderReset;
        return *reset;
    }

    void request(ThemeIcon *icon)
    {
        m_waiting.append(icon);
        if (m_timer.isActive()) {
            return;
        }
        const qint64 since = m_last.isValid() ? m_last.elapsed() : 10000;
        m_timer.start(int(qMax<qint64>(500, 10000 - since)));
    }

private:
    LoaderReset()
    {
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, &LoaderReset::run);
    }

    void run()
    {
        m_last.start();
        if (void *library = dlopen("libKF6IconThemes.so.6", RTLD_NOW | RTLD_NOLOAD)) {
            using Global = QObject *(*)();
            if (auto global = reinterpret_cast<Global>(dlsym(library, "_ZN11KIconLoader6globalEv"))) {
                QMetaObject::invokeMethod(global(), "newIconLoader", Qt::DirectConnection);
            }
            dlclose(library);
        }
        const auto waiting = std::exchange(m_waiting, {});
        for (const auto &icon : waiting) {
            if (icon) {
                icon->refresh();
            }
        }
    }

    QTimer m_timer;
    QElapsedTimer m_last;
    QList<QPointer<ThemeIcon>> m_waiting;
};

// The scale icons were last drawn at in this process, a better guess for a
// window not on screen yet than its screen's, which Wayland rounds up.
qreal &lastDpr()
{
    static qreal dpr = 0;
    return dpr;
}

// The icon theme and colours in use: an icon drawn ahead under others is
// drawn again.
QString currentLook()
{
    return QIcon::themeName() + QLatin1Char('/') + QString::number(QGuiApplication::palette().cacheKey());
}

// A pop-up built ahead of its first opening (Start) still drew every icon in
// the first frame of that opening, tens of milliseconds in one go. Icons
// whose window is not shown are drawn here instead, a few milliseconds at a
// time once the process has been quiet for a while, so it adds nothing to
// signing in.
class Ahead : public QObject
{
public:
    static Ahead &instance()
    {
        static auto *ahead = new Ahead;
        return *ahead;
    }

    void add(ThemeIcon *icon)
    {
        m_waiting.append(icon);
        m_timer.start(quiet);
    }

private:
    static constexpr int quiet = 4000;

    Ahead()
    {
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, &Ahead::run);
    }

    void run()
    {
        QElapsedTimer spent;
        spent.start();
        while (!m_waiting.isEmpty() && spent.elapsed() < 3) {
            if (const auto icon = m_waiting.takeFirst()) {
                icon->drawAhead();
            }
        }
        if (!m_waiting.isEmpty()) {
            m_timer.start(30);
        }
    }

    QTimer m_timer;
    QList<QPointer<ThemeIcon>> m_waiting;
};

// An update replaces a file in well under a second, but a whole upgrade can
// keep a package's icons in flux for a while.
constexpr std::array retryDelays{1000, 3000, 10000, 30000, 60000};

// The icon drawn centred in a square, as the item shows it; an icon that is
// not square keeps its shape inside.
// With `fit`, a picture smaller than asked for is scaled up to fill it, as
// KIconLoader does for theme icons; Qt's own engine, which draws an icon
// read straight from its file, leaves it at its own size.
QPixmap iconPixmap(const QIcon &icon, QSize size, qreal dpr, bool fit)
{
    QPixmap pixmap = icon.pixmap(size, dpr);
    const QSize wanted = size * dpr;
    if (fit && !pixmap.isNull() && pixmap.width() < wanted.width() && pixmap.height() < wanted.height()) {
        pixmap = pixmap.scaled(wanted, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        pixmap.setDevicePixelRatio(dpr);
    }
    return pixmap;
}

QImage renderSquare(const QIcon &icon, int side, qreal dpr, bool fit)
{
    QImage canvas(QSize(side, side) * dpr, QImage::Format_ARGB32_Premultiplied);
    canvas.setDevicePixelRatio(dpr);
    canvas.fill(Qt::transparent);
    const QPixmap pixmap = iconPixmap(icon, QSize(side, side), dpr, fit);
    const QSizeF drawn = QSizeF(pixmap.size()) / pixmap.devicePixelRatio();
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawPixmap(QRectF((side - drawn.width()) / 2, (side - drawn.height()) / 2, drawn.width(), drawn.height()), pixmap,
                       QRectF(pixmap.rect()));
    return canvas;
}
}

ThemeIcon::ThemeIcon(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setImplicitSize(24, 24);
    setAntialiasing(true);
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &ThemeIcon::reload);
}

void ThemeIcon::setName(const QString &name)
{
    if (m_name != name) {
        m_name = name;
        resolve();
    }
}

void ThemeIcon::setFallback(const QString &fallback)
{
    if (m_fallback != fallback) {
        m_fallback = fallback;
        resolve();
    }
}

void ThemeIcon::setSource(const QVariant &source)
{
    m_source = source;
    resolve();
}

void ThemeIcon::setTrim(bool trim)
{
    if (m_trim != trim) {
        m_trim = trim;
        Q_EMIT trimChanged();
        refresh();
    }
}

void ThemeIcon::setContentScale(qreal scale)
{
    scale = qBound(0.1, scale, 1.0);
    if (!qFuzzyCompare(m_contentScale, scale)) {
        m_contentScale = scale;
        Q_EMIT trimChanged();
        refresh();
    }
}

QIcon ThemeIcon::iconFor(const QString &name) const
{
    // A name may carry its own fallbacks, "x-office-spreadsheet,text-x-generic",
    // the form the Files menus and models already use.
    const QStringList names = name.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (QString source : names) {
        source = source.trimmed();
        if (source.startsWith(QLatin1String("file:"))) {
            source = QUrl(source).toLocalFile();
        }
        QIcon icon;
        if (source.startsWith(QLatin1Char('/'))) {
            if (QFileInfo::exists(source)) {
                icon = QIcon(source);
            }
        } else {
            icon = QIcon::fromTheme(source);
        }
        if (!icon.isNull()) {
            return icon;
        }
    }
    return {};
}

void ThemeIcon::resolve()
{
    m_icon = QIcon();
    m_key.clear();
    m_direct = QIcon();
    m_blank = false;
    m_retries = 0;
    m_retry.stop();
    switch (m_source.metaType().id()) {
    case QMetaType::QIcon:
        m_icon = m_source.value<QIcon>();
        m_key = m_icon.name().isEmpty() ? QStringLiteral("#%1").arg(m_icon.cacheKey()) : m_icon.name();
        break;
    case QMetaType::QImage:
        m_icon = QIcon(QPixmap::fromImage(m_source.value<QImage>()));
        m_key = QStringLiteral("#%1").arg(m_icon.cacheKey());
        break;
    case QMetaType::QPixmap:
        m_icon = QIcon(m_source.value<QPixmap>());
        m_key = QStringLiteral("#%1").arg(m_icon.cacheKey());
        break;
    case QMetaType::QUrl:
        m_icon = iconFor(m_source.toUrl().toString());
        m_key = m_source.toUrl().toString();
        break;
    case QMetaType::QString:
        m_icon = iconFor(m_source.toString());
        m_key = m_source.toString();
        break;
    default:
        break;
    }
    // What was asked for, kept when nothing is found for it so the retries
    // know what to read.
    const QString wanted = m_key;
    if (m_icon.isNull() && !m_name.isEmpty()) {
        m_icon = iconFor(m_name);
        m_key = m_name;
    }
    if (m_icon.isNull() && !m_fallback.isEmpty()) {
        m_icon = QIcon::fromTheme(m_fallback);
        m_key = m_fallback;
    }
    if (m_icon.isNull()) {
        m_key = !wanted.isEmpty() ? wanted : !m_name.isEmpty() ? m_name : m_fallback;
    }
    Q_EMIT nameChanged();
    refresh();
}

QRectF ThemeIcon::visibleBounds(bool *blank)
{
    const QRectF whole(0, 0, 1, 1);
    *blank = false;
    if (m_key.isEmpty()) {
        return whole;
    }
    const auto &cache = boundsCache();
    const auto found = cache.constFind(m_key);
    if (found != cache.constEnd()) {
        return *found;
    }
    // Faint shadows and glows at the edge do not count as the icon.
    constexpr int side = 128;
    constexpr int threshold = 24;
    const QImage image = renderSquare(shown(), side, 1.0, !m_direct.isNull()).convertToFormat(QImage::Format_ARGB32);
    int left = side, top = side, right = -1, bottom = -1;
    for (int y = 0; y < image.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(line[x]) > threshold) {
                left = qMin(left, x);
                right = qMax(right, x);
                top = qMin(top, y);
                bottom = qMax(bottom, y);
            }
        }
    }
    // Measured from a failed load, the bounds would hold for the whole
    // process and leave the icon wrongly sized once it does load.
    if (!hasInk(image)) {
        *blank = true;
        return whole;
    }
    const QRectF bounds = right < left ? whole
                                       : QRectF(qreal(left) / side, qreal(top) / side, qreal(right - left + 1) / side, qreal(bottom - top + 1) / side);
    boundsCache().insert(m_key, bounds);
    return bounds;
}

void ThemeIcon::afterPaint(bool blank)
{
    m_blank = blank;
    if (!blank) {
        m_retries = 0;
        m_retry.stop();
        return;
    }
    if (!m_retry.isActive() && m_retries < int(retryDelays.size())) {
        m_retry.start(retryDelays[m_retries++]);
    }
}

// The file the icon is drawn from: its own path, or the theme file for its
// name. The name the item was given is tried too, since an icon whose loader
// has gone may no longer know its own.
QString ThemeIcon::directFile() const
{
    if (m_key.startsWith(QLatin1Char('#'))) {
        return themeFile(m_icon.name());
    }
    QStringList names{m_icon.name()};
    names += m_key.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (QString name : std::as_const(names)) {
        name = name.trimmed();
        if (name.startsWith(QLatin1String("file:"))) {
            name = QUrl(name).toLocalFile();
        }
        const QString file = name.startsWith(QLatin1Char('/')) ? (QFileInfo::exists(name) ? name : QString()) : themeFile(name);
        if (!file.isEmpty()) {
            return file;
        }
    }
    return {};
}

void ThemeIcon::reload()
{
    if (!m_blank) {
        return;
    }
    // A name that found nothing when it was set may find its icon now.
    const bool lost = m_icon.isNull();
    if (lost && !m_key.startsWith(QLatin1Char('#'))) {
        const QIcon again = iconFor(m_key);
        if (!again.isNull()) {
            m_icon = again;
        }
    }
    // A fresh read of the icon's own file, past the loader's memory of the
    // failed one. Only when there is no file to read, and the loader drew
    // nothing for an icon it does know, is the loader reset.
    const QString file = directFile();
    if (!file.isEmpty()) {
        m_direct = QIcon(file);
    }
    boundsCache().remove(m_key);
    if (file.isEmpty() && !lost) {
        LoaderReset::instance().request(this);
    } else {
        refresh();
    }
}

void ThemeIcon::reloadSoon()
{
    // Not while the window is opening: its first frame goes out with the
    // blank, and the retry follows once it is up. Opening and closing
    // quickly only moves the one retry along.
    if (m_blank) {
        m_retries = 0;
        m_retry.start(400);
    }
}

void ThemeIcon::itemChange(ItemChange change, const ItemChangeData &data)
{
    // Once the timed retries are used up, an icon still blank is tried again
    // each time it is shown, so opening Start again brings it back.
    if (change == ItemSceneChange) {
        disconnect(m_windowShown);
        if (data.window) {
            m_windowShown = connect(data.window, &QWindow::visibleChanged, this, [this](bool shown) {
                if (shown) {
                    reloadSoon();
                }
            });
            // What was drawn ahead still holds; updatePolish checks it.
            polish();
        }
    } else if (change == ItemVisibleHasChanged && data.boolValue) {
        reloadSoon();
    } else if (change == ItemDevicePixelRatioHasChanged) {
        refresh();
    }
    QQuickPaintedItem::itemChange(change, data);
}

void ThemeIcon::refresh()
{
    m_aheadSize = QSizeF();
    polish();
    if (!m_aheadAsked && !onScreen()) {
        m_aheadAsked = true;
        Ahead::instance().add(this);
    }
}

bool ThemeIcon::onScreen() const
{
    return window() && window()->isVisible();
}

void ThemeIcon::drawAhead()
{
    m_aheadAsked = false;
    if (onScreen() || width() <= 0 || height() <= 0) {
        return;
    }
    const qreal dpr = lastDpr() > 0 ? lastDpr() : window() ? window()->effectiveDevicePixelRatio() : 1.0;
    bool blank = false;
    QImage frame = render(dpr, &blank);
    if (blank || frame.isNull()) {
        return;
    }
    QMutexLocker locker(&m_frameLock);
    m_frame = std::move(frame);
    m_frameDpr = dpr;
    m_aheadSize = size();
    m_aheadLook = currentLook();
}

void ThemeIcon::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size()) {
        refresh();
    }
}

void ThemeIcon::updatePolish()
{
    QQuickPaintedItem::updatePolish();
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    lastDpr() = dpr;
    if (!m_aheadSize.isEmpty() && m_aheadSize == size() && qFuzzyCompare(m_frameDpr, dpr) && m_aheadLook == currentLook()) {
        m_aheadSize = QSizeF();
        update();
        afterPaint(false);
        return;
    }
    m_aheadSize = QSizeF();
    bool blank = false;
    QImage frame = render(dpr, &blank);
    {
        QMutexLocker locker(&m_frameLock);
        m_frame = std::move(frame);
        m_frameDpr = dpr;
    }
    update();
    afterPaint(blank);
}

// The whole item, in device pixels, drawn here on the GUI thread.
QImage ThemeIcon::render(qreal dpr, bool *blank)
{
    *blank = false;
    if (width() <= 0 || height() <= 0) {
        return {};
    }
    const QIcon &icon = shown();
    if (icon.isNull()) {
        // A name that found nothing, or an icon whose loader has gone.
        *blank = !m_key.isEmpty();
        return {};
    }
    QImage frame(qMax(1, qCeil(width() * dpr)), qMax(1, qCeil(height() * dpr)), QImage::Format_ARGB32_Premultiplied);
    frame.fill(Qt::transparent);
    QPainter painter(&frame);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);

    if (!m_trim) {
        const QPixmap pixmap = iconPixmap(icon, QSize(int(width()), int(height())), dpr, !m_direct.isNull());
        if (pixmap.isNull()) {
            *blank = true;
            return {};
        }
        // Drawn in device pixels, as it came out.
        QPixmap device = pixmap;
        device.setDevicePixelRatio(1.0);
        painter.drawPixmap(QPoint(qRound((frame.width() - device.width()) / 2.0), qRound((frame.height() - device.height()) / 2.0)), device);
        *blank = !hasInk(device.toImage());
        return frame;
    }

    // The visible part fills the box's height (contentScale of the item) and
    // sits in its centre, so a row of icons shares one height whatever each
    // file's shape: fitting both ways left wide icons, like a folder, shorter
    // than tall ones. A very wide icon may run up to a quarter past the box
    // before it is held to that width. The whole icon is drawn as large as
    // that needs, so it is rendered sharp at that size rather than stretched.
    bool blankBounds = false;
    const QRectF bounds = visibleBounds(&blankBounds);
    const qreal boxW = width() * m_contentScale;
    const qreal boxH = height() * m_contentScale;
    const qreal full = qMin(boxW * 1.25 / bounds.width(), boxH / bounds.height());
    // Worked out in screen pixels: the icon is rasterised once at the size
    // it is shown and drawn on whole pixels, unscaled. Drawing it a fraction
    // larger or a fraction of a pixel along resampled the finished picture
    // and softened every edge in it.
    const int side = qMax(1, qRound(full * dpr));
    const QImage image = renderSquare(icon, side, 1.0, !m_direct.isNull());
    const QPointF centre = bounds.center() * side;
    painter.drawImage(QPoint(qRound(width() * dpr / 2 - centre.x()), qRound(height() * dpr / 2 - centre.y())), image);
    *blank = blankBounds || !hasInk(image);
    return frame;
}

void ThemeIcon::paint(QPainter *painter)
{
    // On the render thread: only the picture updatePolish() made is used
    // here, never the icon itself.
    QMutexLocker locker(&m_frameLock);
    if (m_frame.isNull()) {
        return;
    }
    painter->save();
    painter->scale(1 / m_frameDpr, 1 / m_frameDpr);
    painter->drawImage(QPoint(0, 0), m_frame);
    painter->restore();
}
