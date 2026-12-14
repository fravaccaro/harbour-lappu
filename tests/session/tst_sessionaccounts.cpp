#include <QDir>
#include <QFile>
#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxyFactory>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>

#include "lappu/config.h"
#include "lappu/notescache.h"
#include "lappu/notesmodel.h"
#include "lappu/session.h"

// Just enough of a Nextcloud server to answer the login flow, the capability
// probe, a pull and a write. It records every write to the notes so a test
// can say what was offered and to which account.
class FakeServer : public QObject
{
    Q_OBJECT

public:
    ~FakeServer() override
    {
        // The connections outlive the members they read, so they are cut
        // before the socket children are taken down with the server.
        const QList<QTcpSocket *> sockets = m_server.findChildren<QTcpSocket *>();
        for (int i = 0; i < sockets.size(); ++i)
            disconnect(sockets.at(i), nullptr, this, nullptr);
        m_server.close();
    }

    bool start()
    {
        connect(&m_server, &QTcpServer::newConnection, this, &FakeServer::onNewConnection);
        return m_server.listen(QHostAddress::LocalHost, 0);
    }

    QString baseUrl() const
    {
        return QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort());
    }

    void setLoginName(const QString &name) { m_loginName = name; }
    void acceptWrites(bool accept) { m_acceptWrites = accept; }

    QVector<QByteArray> noteWrites;
    int notesRead = 0;

private slots:
    void onNewConnection()
    {
        while (m_server.hasPendingConnections())
        {
            QTcpSocket *socket = m_server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
                handleAvailable(socket);
            });
            connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
                m_buffers.remove(socket);
                socket->deleteLater();
            });
        }
    }

private:
    static QByteArray json(const QJsonObject &object)
    {
        return QJsonDocument(object).toJson(QJsonDocument::Compact);
    }

    static QByteArray replyBytes(int status, const QByteArray &body)
    {
        const QByteArray reason = status == 200 ? QByteArray("OK")
                                                : QByteArray("Unauthorized");
        QByteArray reply = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reason
                + "\r\nContent-Type: application/json\r\nContent-Length: "
                + QByteArray::number(body.size())
                + "\r\nConnection: keep-alive\r\n\r\n" + body;
        return reply;
    }

    void handleAvailable(QTcpSocket *socket)
    {
        QByteArray &buffer = m_buffers[socket];
        buffer.append(socket->readAll());
        forever
        {
            const int end = buffer.indexOf("\r\n\r\n");
            if (end < 0)
                return;

            const QList<QByteArray> lines = buffer.left(end).split('\n');
            int length = 0;
            for (int i = 1; i < lines.size(); ++i)
            {
                const QByteArray line = lines.at(i).trimmed();
                const int colon = line.indexOf(':');
                if (colon > 0
                        && line.left(colon).trimmed().toLower() == "content-length")
                {
                    length = line.mid(colon + 1).trimmed().toInt();
                }
            }

            const int total = end + 4 + length;
            if (buffer.size() < total)
                return;

            const QByteArray requestLine = lines.value(0).trimmed();
            const QByteArray body = buffer.mid(end + 4, length);
            buffer.remove(0, total);
            answer(socket, requestLine, body);
        }
    }

    void answer(QTcpSocket *socket, const QByteArray &requestLine, const QByteArray &body)
    {
        const QList<QByteArray> parts = requestLine.split(' ');
        const QByteArray method = parts.value(0);
        QByteArray path = parts.value(1);
        const int query = path.indexOf('?');
        if (query >= 0)
            path = path.left(query);

        if (path == "/index.php/login/v2" && method == "POST")
        {
            QJsonObject poll;
            poll.insert(QStringLiteral("token"), QStringLiteral("test-token"));
            poll.insert(QStringLiteral("endpoint"),
                        baseUrl() + QStringLiteral("/index.php/login/v2/poll"));
            QJsonObject answer;
            answer.insert(QStringLiteral("poll"), poll);
            answer.insert(QStringLiteral("login"), baseUrl() + QStringLiteral("/login"));
            socket->write(replyBytes(200, json(answer)));
            return;
        }

        if (path == "/index.php/login/v2/poll" && method == "POST")
        {
            QJsonObject answer;
            answer.insert(QStringLiteral("server"), baseUrl());
            answer.insert(QStringLiteral("loginName"), m_loginName);
            answer.insert(QStringLiteral("appPassword"),
                          QStringLiteral("app-password-") + m_loginName);
            socket->write(replyBytes(200, json(answer)));
            return;
        }

        if (path.startsWith("/ocs/v1.php/cloud/capabilities"))
        {
            QJsonObject app;
            app.insert(QStringLiteral("api_base"),
                       QStringLiteral("/index.php/apps/qownnotes/api/v1/"));
            app.insert(QStringLiteral("tags"),
                       QJsonObject({{QStringLiteral("available"), false}}));
            app.insert(QStringLiteral("trash_app"), false);
            app.insert(QStringLiteral("versions_app"), false);

            QJsonObject capabilities;
            capabilities.insert(QStringLiteral("qownnotes"), app);
            QJsonObject data;
            data.insert(QStringLiteral("capabilities"), capabilities);
            QJsonObject ocs;
            ocs.insert(QStringLiteral("data"), data);
            QJsonObject answer;
            answer.insert(QStringLiteral("ocs"), ocs);
            socket->write(replyBytes(200, json(answer)));
            return;
        }

        if (path.endsWith("/subfolders"))
        {
            QJsonObject answer;
            answer.insert(QStringLiteral("children"), QJsonArray());
            socket->write(replyBytes(200, json(answer)));
            return;
        }

        if (path.endsWith("/notes") && method == "GET")
        {
            ++notesRead;
            socket->write(replyBytes(200, QByteArray("[]")));
            return;
        }

        if (path.contains("/notes"))
        {
            noteWrites.append(body);
            if (m_acceptWrites)
            {
                QJsonObject note;
                note.insert(QStringLiteral("id"), 42);
                note.insert(QStringLiteral("etag"), QStringLiteral("etag-42"));
                note.insert(QStringLiteral("title"), QStringLiteral("Alice secret"));
                note.insert(QStringLiteral("content"), QStringLiteral("Alice secret"));
                note.insert(QStringLiteral("category"), QString());
                note.insert(QStringLiteral("favorite"), false);
                note.insert(QStringLiteral("readonly"), false);
                note.insert(QStringLiteral("modified"), 1);
                socket->write(replyBytes(200, json(note)));
                return;
            }

            socket->write(replyBytes(401, QByteArray("{\"message\":\"Unauthorized\"}")));
            return;
        }

        socket->write(replyBytes(200, QByteArray("{}")));
    }

    QTcpServer m_server;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    QString m_loginName;
    bool m_acceptWrites = false;
};

class TestSessionAccounts : public QObject
{
    Q_OBJECT

private:
    static void removeStoredData()
    {
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                .removeRecursively();
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
                .removeRecursively();
    }

    static QString dataDirectory()
    {
        return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    }

    static int writesCarrying(const QVector<QByteArray> &writes, const QByteArray &text)
    {
        int count = 0;
        for (int i = 0; i < writes.size(); ++i)
        {
            if (writes.at(i).contains(text))
                ++count;
        }
        return count;
    }

private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("org.frapps.test"));
        QCoreApplication::setApplicationName(QStringLiteral("lappu-session-test"));
        QStandardPaths::setTestModeEnabled(true);
        QNetworkProxyFactory::setUseSystemConfiguration(false);
    }

    void aPendingNoteIsNotOfferedToAnotherAccount()
    {
        removeStoredData();
        FakeServer server;
        QVERIFY(server.start());

        Config config;
        config.setServerUrl(server.baseUrl());
        config.setUsername(QStringLiteral("alice"));
        config.setPassword(QStringLiteral("alice-password"));
        NotesModel notes;
        Session session(&config, &notes);

        QVERIFY(session.saveNote(0, QStringLiteral("Alice secret"),
                                 QStringLiteral("Alice secret"), QString(),
                                 false, QString()) < 0);
        // The write is refused, as a revoked app password would be.
        QTRY_VERIFY_WITH_TIMEOUT(!config.isConfigured(), 10000);
        QCOMPARE(server.noteWrites.size(), 1);
        QVERIFY(server.noteWrites.first().contains("Alice secret"));

        // Alice's row is still owed, in her own store.
        {
            NotesCache alice(dataDirectory());
            QVERIFY(alice.bindAccount(server.baseUrl(), QStringLiteral("alice")));
            QVERIFY(alice.open());
            QCOMPARE(alice.dirtyCount(), 1);
        }

        // Another user signs in on the same server. Nothing of Alice's may
        // be offered, and Bob's store starts empty.
        server.setLoginName(QStringLiteral("bob"));
        session.startLogin(server.baseUrl());
        QTRY_COMPARE_WITH_TIMEOUT(config.username(), QStringLiteral("bob"), 15000);
        QTRY_VERIFY_WITH_TIMEOUT(server.notesRead > 0, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!session.isBusy(), 10000);
        QTest::qWait(300);

        QCOMPARE(server.noteWrites.size(), 1);
        {
            NotesCache bob(dataDirectory());
            QVERIFY(bob.bindAccount(server.baseUrl(), QStringLiteral("bob")));
            QVERIFY(bob.open());
            QCOMPARE(bob.dirtyCount(), 0);
        }
    }

    void aPendingNoteIsNotOfferedToAnotherServer()
    {
        removeStoredData();
        FakeServer aliceServer;
        QVERIFY(aliceServer.start());

        Config config;
        config.setServerUrl(aliceServer.baseUrl());
        config.setUsername(QStringLiteral("alice"));
        config.setPassword(QStringLiteral("alice-password"));
        NotesModel notes;
        Session session(&config, &notes);

        QVERIFY(session.saveNote(0, QStringLiteral("Alice secret"),
                                 QStringLiteral("Alice secret"), QString(),
                                 false, QString()) < 0);
        QTRY_VERIFY_WITH_TIMEOUT(!config.isConfigured(), 10000);
        QCOMPARE(aliceServer.noteWrites.size(), 1);

        FakeServer bobServer;
        QVERIFY(bobServer.start());
        bobServer.setLoginName(QStringLiteral("bob"));
        session.startLogin(bobServer.baseUrl());
        QTRY_COMPARE_WITH_TIMEOUT(config.serverUrl(), bobServer.baseUrl(), 15000);
        QTRY_VERIFY_WITH_TIMEOUT(bobServer.notesRead > 0, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!session.isBusy(), 10000);
        QTest::qWait(300);

        QVERIFY(bobServer.noteWrites.isEmpty());
        QCOMPARE(aliceServer.noteWrites.size(), 1);
    }

    void loggingOutDeletesTheAccountsFile()
    {
        removeStoredData();
        FakeServer server;
        QVERIFY(server.start());

        Config config;
        config.setServerUrl(server.baseUrl());
        config.setUsername(QStringLiteral("alice"));
        config.setPassword(QStringLiteral("alice-password"));
        NotesModel notes;
        Session session(&config, &notes);

        QVERIFY(session.saveNote(0, QStringLiteral("Alice secret"),
                                 QStringLiteral("Alice secret"), QString(),
                                 false, QString()) < 0);

        const QString path = dataDirectory() + QStringLiteral("/notes-")
                + NotesCache::accountKey(server.baseUrl(), QStringLiteral("alice"))
                + QStringLiteral(".sqlite");
        QVERIFY(QFile::exists(path));

        // Signing out is the one act that drops what has not been sent, and
        // the file goes rather than being left with deleted rows in it.
        session.logout();
        QVERIFY(!QFile::exists(path));

        NotesCache alice(dataDirectory());
        QVERIFY(alice.bindAccount(server.baseUrl(), QStringLiteral("alice")));
        QVERIFY(alice.open());
        QCOMPARE(alice.dirtyCount(), 0);
    }

    void signingBackInAsTheSameAccountStillSendsWhatIsOwed()
    {
        removeStoredData();
        FakeServer server;
        QVERIFY(server.start());

        Config config;
        config.setServerUrl(server.baseUrl());
        config.setUsername(QStringLiteral("alice"));
        config.setPassword(QStringLiteral("alice-password"));
        NotesModel notes;
        Session session(&config, &notes);

        QVERIFY(session.saveNote(0, QStringLiteral("Alice secret"),
                                 QStringLiteral("Alice secret"), QString(),
                                 false, QString()) < 0);
        QTRY_VERIFY_WITH_TIMEOUT(!config.isConfigured(), 10000);
        QCOMPARE(server.noteWrites.size(), 1);

        // The server takes writes again and Alice signs in as herself.
        server.acceptWrites(true);
        server.setLoginName(QStringLiteral("alice"));
        session.startLogin(server.baseUrl());
        QTRY_COMPARE_WITH_TIMEOUT(config.username(), QStringLiteral("alice"), 15000);
        QTRY_COMPARE_WITH_TIMEOUT(server.noteWrites.size(), 2, 15000);
        QVERIFY(server.noteWrites.at(1).contains("Alice secret"));
        QTRY_COMPARE_WITH_TIMEOUT(session.owedCount(), 0, 10000);
    }
};

QTEST_GUILESS_MAIN(TestSessionAccounts)

#include "tst_sessionaccounts.moc"
