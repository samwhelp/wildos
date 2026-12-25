#pragma once

#include <QObject>
#include <QStringList>
#include <QUrl>

class KJob;

// The Run box (Win+R), as Windows 11 has it: type the name of a program,
// folder, document or web address and it opens. It runs from sign-in
// beside the clipboard, so the shortcut only shows or hides it.
//
// What is typed is read the way Windows reads it, in this order: the
// Windows names people know (cmd, control, ms-settings:, shell:downloads),
// a web address or other link, a file or folder, then a program. A program
// with a window starts on its own; one without (ping, htop) opens in
// Terminal, which stays open afterwards so its output can be read, and so
// does anything written as a shell command line (pipes, &&, redirects).
//
// Run as administrator (or Ctrl+Shift+Enter) asks for an administrator's
// password through polkit: a program starts as root with pkexec, a command
// line runs as root in Terminal, and a folder or document opens through
// kio-admin, the way Files opens folders as an administrator.
//
// Files typed in open as a double click in Files opens them: a downloaded
// program or script asks first (App Bridge) unless it is installed on the
// system, and a Windows program goes to Windows mode.
class RunApp : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool shown READ shown WRITE setShown NOTIFY shownChanged)
    // What was run before, newest first, as Windows keeps it.
    Q_PROPERTY(QStringList history READ history NOTIFY historyChanged)
    // Counts each opening, so the window can tell a fresh one.
    Q_PROPERTY(int opened READ opened NOTIFY shownChanged)
    // A folder dialog is open from Browse; the box steps aside meanwhile.
    Q_PROPERTY(bool browsing READ browsing WRITE setBrowsing NOTIFY browsingChanged)

public:
    explicit RunApp(QObject *parent = nullptr);

    bool shown() const { return m_shown; }
    void setShown(bool shown);
    QStringList history() const { return m_history; }
    int opened() const { return m_opened; }
    bool browsing() const { return m_browsing; }
    void setBrowsing(bool browsing);

    // The shortcut again hides it; --daemon starts hidden.
    void handle(const QStringList &arguments);

    // Starts what was typed. Returns an empty string once it is on its
    // way, which also hides the box; otherwise the reason it cannot, shown
    // in the box. A launch that fails later brings the box back with the
    // reason (failed).
    Q_INVOKABLE QString run(const QString &text, bool admin);
    // History entries, then files and folders, that start with the text.
    Q_INVOKABLE QStringList complete(const QString &text) const;
    Q_INVOKABLE void forget(const QString &entry);
    // A file picked with Browse, as it goes in the box.
    Q_INVOKABLE QString quotedPath(const QUrl &url) const;
    Q_INVOKABLE QUrl homeUrl() const;

Q_SIGNALS:
    void shownChanged();
    void historyChanged();
    void browsingChanged();
    void failed(const QString &text, const QString &message);

private:
    QString start(const QString &text, const QString &expanded, bool admin);
    QString startCommand(const QString &text, const QStringList &argv, bool admin);
    QString startPath(const QString &text, const QString &path, const QStringList &arguments, bool admin);
    void startShellLine(const QString &text, const QString &line, bool admin);
    void startProgram(const QString &text, const QString &program, const QStringList &arguments, bool admin, const QString &desktopName);
    void startApp(const QString &text, const QString &desktopId, const QStringList &arguments, bool admin);
    void openUrl(const QString &text, const QUrl &url);
    void openSettings(const QString &text, const QString &page);
    void watch(const QString &text, KJob *job);
    void remember(const QString &text);

    bool m_shown = false;
    bool m_browsing = false;
    int m_opened = 0;
    QStringList m_history;
};
