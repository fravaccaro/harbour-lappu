#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include "lappu/notescache.h"

class TestNotesCache : public QObject
{
    Q_OBJECT

private:
    LocalNote dirtyNote(qint64 id, const QString &title) const
    {
        LocalNote note;
        note.id = id;
        note.title = title;
        note.content = title;
        note.category = QStringLiteral("Notes");
        note.modified = 1;
        note.dirty = true;
        return note;
    }

    QString accountPath(const QString &directory, const QString &server,
                        const QString &user) const
    {
        return directory + QStringLiteral("/notes-")
                + NotesCache::accountKey(server, user) + QStringLiteral(".sqlite");
    }

private slots:
    void accountKeyNamesTheSameAccountTheSameWay();
    void anotherAccountDoesNotSeeWhatIsOwed();
    void whatIsOwedWaitsForItsOwnAccount();
    void sameAccountKeepsItsCache();
    void noAccountKeepsNothing();
    void legacyCacheGoesToTheSignedInAccount();
    void discardAccountRemovesOnlyItsOwnFile();
};

void TestNotesCache::accountKeyNamesTheSameAccountTheSameWay()
{
    const QString key = NotesCache::accountKey(QStringLiteral("https://cloud.example.org"),
                                               QStringLiteral("alice"));
    QVERIFY(!key.isEmpty());

    // The same server written another way is the same account.
    QCOMPARE(NotesCache::accountKey(QStringLiteral("cloud.example.org/"),
                                    QStringLiteral("alice")),
             key);
    QCOMPARE(NotesCache::accountKey(QStringLiteral("HTTPS://Cloud.Example.ORG"),
                                    QStringLiteral("alice")),
             key);

    // Another user or another server is another account, and no account at
    // all keeps nothing.
    QVERIFY(key != NotesCache::accountKey(QStringLiteral("https://cloud.example.org"),
                                          QStringLiteral("bob")));
    QVERIFY(key != NotesCache::accountKey(QStringLiteral("https://other.example.org"),
                                          QStringLiteral("alice")));
    QVERIFY(NotesCache::accountKey(QString(), QStringLiteral("alice")).isEmpty());
    QVERIFY(NotesCache::accountKey(QStringLiteral("https://cloud.example.org"),
                                   QString()).isEmpty());
}

void TestNotesCache::anotherAccountDoesNotSeeWhatIsOwed()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    {
        NotesCache cache(dir.path());
        QVERIFY(cache.bindAccount(QStringLiteral("https://cloud.example.org"),
                                  QStringLiteral("alice")));
        QVERIFY(cache.open());
        QVERIFY(cache.upsertLocal(dirtyNote(5, QStringLiteral("Alice's secret"))));
        QCOMPARE(cache.dirtyCount(), 1);
    }

    // Alice's password was refused and Bob signed in on the same server. The
    // pending note must not be offered to Bob, nor even shown to him.
    NotesCache other(dir.path());
    QVERIFY(other.bindAccount(QStringLiteral("https://cloud.example.org"),
                              QStringLiteral("bob")));
    QVERIFY(other.open());
    QCOMPARE(other.dirtyCount(), 0);
    QVERIFY(other.dirtyNotes().isEmpty());
    QCOMPARE(other.note(5).id, qint64(0));
}

void TestNotesCache::whatIsOwedWaitsForItsOwnAccount()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString server = QStringLiteral("https://cloud.example.org");
    {
        NotesCache alice(dir.path());
        QVERIFY(alice.bindAccount(server, QStringLiteral("alice")));
        QVERIFY(alice.open());
        QVERIFY(alice.upsertLocal(dirtyNote(5, QStringLiteral("Alice's note"))));
    }
    {
        NotesCache bob(dir.path());
        QVERIFY(bob.bindAccount(server, QStringLiteral("bob")));
        QVERIFY(bob.open());
        QVERIFY(bob.upsertLocal(dirtyNote(7, QStringLiteral("Bob's note"))));
    }

    QVERIFY(QFile::exists(accountPath(dir.path(), server, QStringLiteral("alice"))));
    QVERIFY(QFile::exists(accountPath(dir.path(), server, QStringLiteral("bob"))));

    // Signing back in as Alice finds what Alice had not sent, and none of
    // Bob's.
    NotesCache aliceAgain(dir.path());
    QVERIFY(aliceAgain.bindAccount(server, QStringLiteral("alice")));
    QVERIFY(aliceAgain.open());
    QCOMPARE(aliceAgain.dirtyCount(), 1);
    QCOMPARE(aliceAgain.note(5).title, QStringLiteral("Alice's note"));
    QCOMPARE(aliceAgain.note(7).id, qint64(0));
}

void TestNotesCache::sameAccountKeepsItsCache()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString server = QStringLiteral("https://cloud.example.org");
    {
        NotesCache cache(dir.path());
        QVERIFY(cache.bindAccount(server, QStringLiteral("alice")));
        QVERIFY(cache.open());
        QVERIFY(cache.upsertLocal(dirtyNote(5, QStringLiteral("Still here"))));
    }

    NotesCache again(dir.path());
    QVERIFY(again.bindAccount(server, QStringLiteral("alice")));
    QVERIFY(!again.bindAccount(server, QStringLiteral("alice")));
    QVERIFY(again.open());
    QCOMPARE(again.dirtyCount(), 1);
    QCOMPARE(again.note(5).title, QStringLiteral("Still here"));
}

void TestNotesCache::noAccountKeepsNothing()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // A legacy file must not be opened, or claimed, while nobody is signed in.
    const QString legacy = dir.path() + QStringLiteral("/notes.sqlite");
    QFile file(legacy);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("legacy");
    file.close();

    NotesCache nobody(dir.path());
    QVERIFY(nobody.open());
    QVERIFY(nobody.upsertLocal(dirtyNote(5, QStringLiteral("Nobody's note"))));
    QCOMPARE(nobody.dirtyCount(), 1);
    QVERIFY(QFile::exists(legacy));
}

void TestNotesCache::legacyCacheGoesToTheSignedInAccount()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString server = QStringLiteral("https://cloud.example.org");
    const QString account = accountPath(dir.path(), server, QStringLiteral("alice"));
    {
        NotesCache cache(dir.path());
        QVERIFY(cache.bindAccount(server, QStringLiteral("alice")));
        QVERIFY(cache.open());
        QVERIFY(cache.upsertLocal(dirtyNote(5, QStringLiteral("Kept across the upgrade"))));
    }

    // A build from before accounts were told apart kept one notes.sqlite.
    const QString legacy = dir.path() + QStringLiteral("/notes.sqlite");
    QVERIFY(QFile::rename(account, legacy));

    {
        NotesCache migrated(dir.path());
        QVERIFY(migrated.bindAccount(server, QStringLiteral("alice")));
        QVERIFY(migrated.open());
        QCOMPARE(migrated.dirtyCount(), 1);
        QCOMPARE(migrated.note(5).title, QStringLiteral("Kept across the upgrade"));
    }
    QVERIFY(QFile::exists(account));
    QVERIFY(!QFile::exists(legacy));

    // It was Alice's, so Bob starts with nothing.
    NotesCache bob(dir.path());
    QVERIFY(bob.bindAccount(server, QStringLiteral("bob")));
    QVERIFY(bob.open());
    QCOMPARE(bob.dirtyCount(), 0);
}

void TestNotesCache::discardAccountRemovesOnlyItsOwnFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString server = QStringLiteral("https://cloud.example.org");
    const QString alicePath = accountPath(dir.path(), server, QStringLiteral("alice"));
    const QString bobPath = accountPath(dir.path(), server, QStringLiteral("bob"));
    {
        NotesCache alice(dir.path());
        QVERIFY(alice.bindAccount(server, QStringLiteral("alice")));
        QVERIFY(alice.open());
        QVERIFY(alice.upsertLocal(dirtyNote(5, QStringLiteral("Alice's note"))));
    }
    {
        NotesCache bob(dir.path());
        QVERIFY(bob.bindAccount(server, QStringLiteral("bob")));
        QVERIFY(bob.open());
        QVERIFY(bob.upsertLocal(dirtyNote(7, QStringLiteral("Bob's note"))));
    }

    NotesCache alice(dir.path());
    QVERIFY(alice.bindAccount(server, QStringLiteral("alice")));
    QVERIFY(alice.open());

    // SQLite may leave a log beside the database; it goes with it.
    QFile log(alicePath + QStringLiteral("-wal"));
    QVERIFY(log.open(QIODevice::WriteOnly));
    log.write("a row that was not checkpointed");
    log.close();

    QVERIFY(alice.discardAccount());
    QVERIFY(!QFile::exists(alicePath));
    QVERIFY(!QFile::exists(alicePath + QStringLiteral("-wal")));
    QVERIFY(!alice.belongsTo(server, QStringLiteral("alice")));

    // Bob's file was never this account's to drop.
    QVERIFY(QFile::exists(bobPath));
    NotesCache bob(dir.path());
    QVERIFY(bob.bindAccount(server, QStringLiteral("bob")));
    QVERIFY(bob.open());
    QCOMPARE(bob.dirtyCount(), 1);

    // Signing back in as Alice starts with nothing rather than her old rows.
    NotesCache aliceAgain(dir.path());
    QVERIFY(aliceAgain.bindAccount(server, QStringLiteral("alice")));
    QVERIFY(aliceAgain.open());
    QCOMPARE(aliceAgain.dirtyCount(), 0);
}

QTEST_GUILESS_MAIN(TestNotesCache)

#include "tst_notescache.moc"
