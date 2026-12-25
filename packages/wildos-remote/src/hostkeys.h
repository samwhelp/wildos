#pragma once

#include <QDateTime>
#include <QHash>
#include <QJSValue>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

// Is this the same server as last time? Host identities for SSH, kept in
// ~/.ssh/known_hosts like every other SSH program on the PC uses them.
//
// A host never seen is asked for its key first (ssh-keyscan), and the person
// decides. A host with a key in known_hosts connects straight away: ssh runs
// with StrictHostKeyChecking=yes and compares the key itself, so nothing is
// ever accepted on the way. When ssh turns the key down, the key is looked at
// here and the warning shown (RemoteHostChanged.dc); nothing is changed
// unless the person says the server was rebuilt.
class HostKeys : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(QVariantList known READ known NOTIFY knownChanged)

public:
    static HostKeys *instance();
    static HostKeys *create(QQmlEngine *, QJSEngine *);

    // callback({ state: "known" | "new" | "changed" | "revoked" | "error",
    //   name, keyType, fingerprint, keyLine,
    //   previous: [{ keyType, fingerprint, seen }], error })
    Q_INVOKABLE void check(const QString &host, int port, const QJSValue &callback);
    // Adds the key a check found, in the form the system asks for (hashed
    // names, Debian's default).
    Q_INVOKABLE bool trust(const QString &host, int port, const QString &keyLine);
    // The server was rebuilt: every old key for it goes, the new one is
    // added.
    Q_INVOKABLE bool replace(const QString &host, int port, const QString &keyLine);

    // The entries of ~/.ssh/known_hosts for the Known hosts tab: [{ index,
    // name, hashed, keyType, fingerprint, seen }]. A hashed name is shown
    // as the saved host it matches, if any.
    QVariantList known();
    Q_INVOKABLE void reload();
    Q_INVOKABLE bool forget(int index);

    // ssh turned this server's key down, so the next check asks the server
    // for it. False when that was already done a moment ago, so a key that
    // is turned down again doesn't go round and round.
    bool refused(const QString &host, int port);

    static QString knownHostsFile();
    static QString entryName(const QString &host, int port);
    // SHA256:... for a key line or a public key file's text.
    static QString fingerprint(const QString &keyLine);

Q_SIGNALS:
    void knownChanged();

private:
    explicit HostKeys(QObject *parent = nullptr);
    void remember(const QString &fingerprint);
    QString seen(const QString &fingerprint) const;
    bool append(const QString &line);
    void answer(QJSValue callback, const QVariantMap &result);
    void scan(const QString &host, int port, QStringList types,
              const std::function<void(const QList<QPair<QString, QString>> &offered, const QString &error)> &done);

    QSet<QString> m_lookAgain;
    QHash<QString, QDateTime> m_refused;
    QVariantList m_known;
    bool m_loaded = false;
};
