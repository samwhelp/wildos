#include "netshared.h"

#include <QTest>

// Which networks count as still on Mullvad's closed DNS servers (#538).
class NetSharedTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void mullvadOnly_data()
    {
        QTest::addColumn<QStringList>("servers");
        QTest::addColumn<bool>("moves");
        QTest::newRow("none") << QStringList() << false;
        QTest::newRow("picked in Settings") << QStringList{QStringLiteral("194.242.2.2#dns.mullvad.net"), QStringLiteral("2a07:e340::2#dns.mullvad.net")} << true;
        QTest::newRow("typed by hand") << QStringList{QStringLiteral("194.242.2.4")} << true;
        QTest::newRow("another server too") << QStringList{QStringLiteral("194.242.2.2"), QStringLiteral("192.168.1.1")} << false;
        QTest::newRow("Quad9") << QStringList{QStringLiteral("9.9.9.9#dns.quad9.net")} << false;
    }
    void mullvadOnly()
    {
        QFETCH(QStringList, servers);
        QFETCH(bool, moves);
        QCOMPARE(NetShared::onlyMullvadDns(servers), moves);
    }
    void openKey()
    {
        const QString file = QStringLiteral("client\nauth-user-pass\n<key>\n%1\nMIIE\n-----END PRIVATE KEY-----\n</key>\n");
        QVERIFY(NetShared::openKey(file.arg(QStringLiteral("-----BEGIN PRIVATE KEY-----"))));
        QVERIFY(!NetShared::openKey(file.arg(QStringLiteral("-----BEGIN ENCRYPTED PRIVATE KEY-----"))));
        QVERIFY(!NetShared::openKey(file.arg(QStringLiteral("-----BEGIN RSA PRIVATE KEY-----\nProc-Type: 4,ENCRYPTED"))));
        QVERIFY(!NetShared::openKey(QStringLiteral("client\nkey client.key\n")));
    }
    void mullvadIsNoLongerOffered()
    {
        QVERIFY(!NetShared::provider(QStringLiteral("mullvad")));
        QVERIFY(NetShared::provider(QStringLiteral("quad9")));
    }
};

QTEST_GUILESS_MAIN(NetSharedTest)
#include "netshared_test.moc"
