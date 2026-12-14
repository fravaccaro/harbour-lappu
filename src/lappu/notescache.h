#ifndef LAPPU_NOTESCACHE_H
#define LAPPU_NOTESCACHE_H

#include <QHash>
#include <QObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStringList>
#include <QVector>

#include "types.h"

// Keeps the notes on the device: the last pull, so the pages have something
// to show before the server answers, and the edits the server has not been
// told about yet.
class NotesCache : public QObject
{
    Q_OBJECT

public:
    // The directory the database is kept in, empty for the app's own data
    // directory. A test names one of its own so it cannot touch the notes.
    explicit NotesCache(const QString &directory = QString(), QObject *parent = nullptr);
    ~NotesCache();

    // Binds the cache to the account the notes belong to: the server, named
    // the way Url::normalizeServer() names it, and the user the server
    // authenticated. Every account gets a database of its own, so what one
    // account has not sent is never offered to another and waits for that
    // account to sign in again. An empty server or user is no account, and
    // keeps nothing.
    // Answers whether the binding moved, in which case the database is
    // closed and the caller opens it again.
    bool bindAccount(const QString &server, const QString &user);
    // Whether the cache is bound to this account.
    bool belongsTo(const QString &server, const QString &user) const;
    // The key that names the account, which is what its file is named after.
    static QString accountKey(const QString &server, const QString &user);
    // Removes the bound account's database from the device, for an account
    // being signed out of: the file goes whole rather than being emptied,
    // since an emptied SQLite file can keep the text of a deleted note in its
    // free pages. The binding is let go of with it. Answers whether every
    // file went; false leaves the binding in place for the caller to empty.
    bool discardAccount();

    bool open();
    bool isOpen() const;

    // Every note worth showing, newest first; the ones waiting to be deleted
    // are left out.
    QVector<LocalNote> notes() const;
    LocalNote note(qint64 id) const;
    // The edits waiting for the server, in the order they were made.
    QVector<LocalNote> dirtyNotes() const;
    // How many of them there are: a change or a delete the server has not
    // been told about. Counted in the database rather than by reading every
    // row, since the pages ask it of a session that may hold a thousand.
    int dirtyCount() const;

    // Writes an edit made here and marks it as owed to the server.
    bool upsertLocal(const LocalNote &note);
    // A note written here has no server id yet, so it borrows a negative one.
    qint64 nextTempId() const;
    bool markDeleted(qint64 id);
    // Lets go of what is owed on one note without settling it against any
    // version, so the next pull is free to write the server's over it.
    bool abandonOwed(qint64 id);
    // Adopts a version onto a row without settling it, so an edit still owed
    // to the server is offered again against the version the server has.
    bool setEtag(qint64 id, const QString &etag);
    // The server has the note now, under the id it chose for it.
    bool markClean(qint64 oldId, const LocalNote &note);
    // The same swap for a row that is still owed: the server named the note,
    // and what was going to be sent goes out against the id it has now.
    bool moveOwed(qint64 oldId, const LocalNote &note);
    // Says what a create was offered with, before it is offered: a create
    // whose answer never comes back is one the server may have made, and this
    // is what the listing is read for. Empty lets the note be sent as one the
    // server has never seen.
    bool setCreateMark(qint64 id, const QString &mark);
    bool remove(qint64 id);
    void clear();

    // Takes a pull without losing the edits still owed to the server. False
    // leaves the cache as it was rather than half of a pull short of it.
    bool applyRemote(const QVector<LocalNote> &notes);

    // The tags of the note folder as the server last handed them over, along
    // with the version of the tag database they were read at and whether that
    // database may be written to.
    void applyTags(const QVector<NoteTag> &tags, const QString &etag, bool writable);
    void applyTagLinks(const QVector<TagLink> &links);
    QVector<NoteTag> tags() const;
    QString tagEtag() const;
    bool tagsWritable() const;
    // Every note that carries a tag, each with its tags as paths. A note
    // whose tags are waiting to be sent answers with those rather than with
    // what the server last said, so the pages show the change at once.
    QHash<qint64, QStringList> noteTags() const;
    QStringList tagsOf(qint64 noteId) const;

    // The tags of one note as the user set them, kept until the server takes
    // them. They are written down rather than applied to the links, which are
    // the server's own and are replaced whole by the next read.
    bool setOwedTags(qint64 noteId, const QStringList &paths);
    bool clearOwedTags(qint64 noteId);
    bool owesTags(qint64 noteId) const;
    QStringList owedTags(qint64 noteId) const;
    // The notes whose tags are owed, oldest first.
    QVector<qint64> notesOwingTags() const;
    // Carries what is owed onto the id the server gave a note, for a note
    // tagged here before it had ever been sent.
    bool moveOwedTags(qint64 oldId, qint64 newId);
    // Lets go of every tag the device holds, for an account being left.
    void clearTags();

    // The folders below the note folder as the server last listed them, the
    // empty ones included. They are kept rather than worked out from the
    // notes, which is the one thing that cannot name a folder holding none.
    void applyFolders(const QStringList &paths);
    QStringList folders() const;
    void clearFolders();

private:
    // Lets go of the open database, leaving its file where it is.
    void close();
    // The file the account's notes are kept in, or an in-memory database
    // while no account is signed in.
    QString databasePath();
    // The cache used to be one file for whatever account was signed in
    // before accounts were told apart. The first account opened after that
    // keeps it; a different account finds a file of its own.
    void claimLegacy(const QString &directory, const QString &path);
    bool migrate();
    bool createTagTables();
    // Writes one row as it stands, and answers whether the device took it.
    bool write(const LocalNote &note);
    // The row a note was written against, swapped for the row the server has
    // named, with what is owed on the old id carried over, as one transaction.
    bool replace(qint64 oldId, const LocalNote &note);
    void writeTagState(const QString &etag, bool writable);
    LocalNote readNote(const QSqlQuery &query) const;
    QVector<LocalNote> select(const QString &where) const;
    bool dropMissing(const QVector<LocalNote> &notes);
    bool dropOrphanTags();
    bool forgetTagsOf(qint64 noteId);

    QSqlDatabase m_db;
    // Where the files are kept, empty for the app's own data directory.
    QString m_directory;
    // The account the cache is bound to, as accountKey() names it, or empty
    // while nobody is signed in.
    QString m_accountKey;
    // Names each connection apart, so a database closed and opened again for
    // another account never takes a name still in use.
    int m_connection;
};

#endif
