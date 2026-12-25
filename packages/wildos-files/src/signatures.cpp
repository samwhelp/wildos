#include "signatures.h"

#include "format.h"

#include <QFileInfo>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimeZone>
#include <QTimer>

namespace
{
// The roots Windows trusts for signing programs, from wildos-ui.
// ca-certificates is for websites and leaves most of them out.
const QString caFile = QStringLiteral("/usr/share/wildos-ui/signing-roots.pem");
const QString timeFile = QStringLiteral("/usr/share/wildos-ui/timestamp-roots.pem");

// The CN of a subject line such as "/C=US/O=Valve/CN=Valve", with the
// escaping osslsigncode puts before punctuation ("Notepad\+\+") taken out.
QString commonName(const QString &subject)
{
    const auto match = QRegularExpression(QStringLiteral("/CN=([^/]+)")).match(subject);
    QString name = match.hasMatch() ? match.captured(1).trimmed() : subject.trimmed();
    name.remove(QRegularExpression(QStringLiteral("\\\\(?=.)")));
    return name;
}

QString lineValue(const QString &block, const QString &label)
{
    const auto match = QRegularExpression(QRegularExpression::escape(label) + QStringLiteral("\\s*:\\s*([^\\n]+)")).match(block);
    return match.hasMatch() ? match.captured(1).trimmed() : QString();
}
}

Signatures::Signatures(QObject *parent)
    : QObject(parent)
{
}

Signatures::~Signatures()
{
    if (m_process) {
        m_process->kill();
    }
}

bool Signatures::signable(const QUrl &url)
{
    static const QStringList kinds{QStringLiteral("exe"), QStringLiteral("dll"), QStringLiteral("sys"), QStringLiteral("ocx"), QStringLiteral("msi"),
                                   QStringLiteral("cab"), QStringLiteral("cat"), QStringLiteral("appx"), QStringLiteral("msix")};
    return url.isLocalFile() && kinds.contains(QFileInfo(url.toLocalFile()).suffix().toLower());
}

void Signatures::setUrl(const QUrl &url)
{
    if (url == m_url) {
        return;
    }
    m_url = url;
    Q_EMIT urlChanged();
    m_list.clear();
    if (m_process) {
        m_process->kill();
        m_process->deleteLater();
        m_process = nullptr;
    }
    const QString tool = QStandardPaths::findExecutable(QStringLiteral("osslsigncode"));
    if (!signable(url) || tool.isEmpty() || !QFileInfo(url.toLocalFile()).isFile()) {
        Q_EMIT changed();
        return;
    }
    auto process = new QProcess(this);
    m_process = process;
    process->setProcessChannelMode(QProcess::MergedChannels);
    connect(process, &QProcess::finished, this, [this, process] {
        process->deleteLater();
        if (m_process != process) {
            return;
        }
        m_process = nullptr;
        parse(QString::fromUtf8(process->readAllStandardOutput()));
        Q_EMIT changed();
    });
    QStringList args{QStringLiteral("verify"), QStringLiteral("-ignore-crl")};
    if (QFileInfo::exists(caFile)) {
        args << QStringLiteral("-CAfile") << caFile << QStringLiteral("-TSA-CAfile") << timeFile;
    }
    args << QStringLiteral("-in") << url.toLocalFile();
    process->start(tool, args);
    // A huge installer is hashed whole; that stays within this.
    QTimer::singleShot(30000, process, [process] {
        process->kill();
    });
    Q_EMIT changed();
}

void Signatures::parse(const QString &output)
{
    const QStringList blocks = output.split(QRegularExpression(QStringLiteral("Signature Index:\\s*\\d+")));
    // Before the first index is the file's own summary.
    for (qsizetype i = 1; i < blocks.size(); ++i) {
        const QString &block = blocks.at(i);
        const qsizetype certificate = block.indexOf(QStringLiteral("Signer's certificate:"));
        const QString signerPart = certificate >= 0 ? block.mid(certificate) : block;
        QString when = lineValue(block, QStringLiteral("Timestamp time"));
        if (when.isEmpty()) {
            when = lineValue(block, QStringLiteral("Signing time"));
        }
        QDateTime stamp = QLocale::c().toDateTime(when.simplified().remove(QStringLiteral(" GMT")), QStringLiteral("MMM d HH:mm:ss yyyy"));
        stamp.setTimeZone(QTimeZone::UTC);
        m_list.append(QVariantMap{
            {QStringLiteral("signer"), commonName(lineValue(signerPart, QStringLiteral("Subject")))},
            {QStringLiteral("issuer"), commonName(lineValue(signerPart, QStringLiteral("Issuer")))},
            {QStringLiteral("digest"), lineValue(block, QStringLiteral("Message digest algorithm")).toLower()},
            {QStringLiteral("timestamp"), stamp.isValid() ? Format::longDate(stamp.toLocalTime()) : QString()},
            {QStringLiteral("shortTimestamp"), stamp.isValid() ? Format::date(stamp.toLocalTime()) : QString()},
            // "Timestamp Server Signature verification: ok" is the
            // timestamp's own; the file's signature has its line to itself.
            {QStringLiteral("ok"), QRegularExpression(QStringLiteral("(?m)^Signature verification: ok")).match(block).hasMatch()},
        });
    }
}
