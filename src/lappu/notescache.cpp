#include "notescache.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QStringList>
#include <QUrl>
#include <QVariant>

#include "url.h"

namespace {

QString columns()
{
    return QStringLiteral("id, etag, title, content, category, favorite,"
                          " readonly, dirty, deleted, modified, create_mark");
}

QString createSql()
{
    return QStringLiteral("CREATE TABLE IF NOT EXISTS notes ("
                          "id INTEGER PRIMARY KEY,"
                          "etag TEXT,"
                          "title TEXT,"
                          "content TEXT,"
                          "category TEXT,"
                          "favorite INTEGER DEFAULT 0,"
                          "readonly INTEGER DEFAULT 0,"
                          "dirty INTEGER DEFAULT 0,"
                          "deleted INTEGER DEFAULT 0,"
                          "modified INTEGER DEFAULT 0,"
                          "create_mark TEXT)");
}

// An edit of ours still owed to the server outranks what it sent - unless the
// server already says exactly what we were going to tell it, which is a write
// that landed and whose answer never reached us. Taking the note then settles
// the row, where leaving it owed would offer the same edit again against a
// version that has since moved on and earn a conflict worth nobody's time. A
// delete is never settled this way: the note still being listed is the whole
// of what is owed.
bool stillOwed(const LocalNote &mine, const LocalNote &theirs)
{
    if (!mine.dirty && !mine.deleted)
        return false;

    return mine.deleted || !sameNote(mine, theirs);
}

// The tags are the server's to keep: the tree and the links are replaced
// whole by every read, and only what the user has set and the server has not
// taken yet is the device's own. The version of the tag database the tree was
// read at lives in a table of one row, since it belongs to none of them.
QStringList tagTableSql()
{
    QStringList statements;
    statements.append(QStringLiteral("CREATE TABLE IF NOT EXISTS tags ("
                                     "id INTEGER PRIMARY KEY,"
                                     "path TEXT)"));
    statements.append(QStringLiteral("CREATE TABLE IF NOT EXISTS note_tags ("
                                     "note_id INTEGER,"
                                     "tag_id INTEGER,"
                                     "PRIMARY KEY (note_id, tag_id))"));
    statements.append(QStringLiteral("CREATE TABLE IF NOT EXISTS owed_tags ("
                                     "note_id INTEGER PRIMARY KEY,"
                                     "paths TEXT)"));
    statements.append(QStringLiteral("CREATE TABLE IF NOT EXISTS tag_state ("
                                     "id INTEGER PRIMARY KEY,"
                                     "etag TEXT,"
                                     "writable INTEGER DEFAULT 1)"));
    return statements;
}

// The folders below the note folder are the server's as well, and are
// replaced whole by every read. Only the path is kept: a folder is counted
// by the notes this device holds, and one holding none is a count of zero.
QString folderTableSql()
{
    return QStringLiteral("CREATE TABLE IF NOT EXISTS folders (path TEXT PRIMARY KEY)");
}

// A tag path cannot hold a newline, the server naming a tag on one line, so
// the paths owed on a note are kept as the lines of one field.
QString joinPaths(const QStringList &paths)
{
    return paths.join(QStringLiteral("\n"));
}

QStringList splitPaths(const QString &field)
{
    if (field.isEmpty())
        return QStringList();

    return field.split(QLatin1Char('\n'), QString::SkipEmptyParts);
}

QStringList idList(const QVector<LocalNote> &notes)
{
    QStringList ids;
    for (int i = 0; i < notes.size(); ++i)
        ids.append(QString::number(notes.at(i).id));

    return ids;
}

}

NotesCache::NotesCache(const QString &directory, QObject *parent)
    : QObject(parent)
    , m_directory(directory)
    , m_connection(0)
{
}

NotesCache::~NotesCache()
{
    close();
}

// The server and the user together name the account: the same address on
// another account is another set of notes, and so is another server. Scheme
// and host are case-insensitive, so they are folded before the key is made;
// everything else is taken as it stands. A name that cannot be canonicalised
// is used as given rather than being merged with any other.
QString NotesCache::accountKey(const QString &server, const QString &user)
{
    const QString normalized = Url::normalizeServer(server);
    if (normalized.isEmpty() || user.isEmpty())
        return QString();

    QUrl url(normalized);
    QString canonical = normalized;
    if (url.isValid() && !url.host().isEmpty())
    {
        url.setScheme(url.scheme().toLower());
        url.setHost(url.host().toLower());
        canonical = QString::fromUtf8(url.toEncoded());
    }

    const QByteArray material = canonical.toUtf8() + '\n' + user.toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(material,
                                                        QCryptographicHash::Sha256)
                                       .toHex());
}

bool NotesCache::belongsTo(const QString &server, const QString &user) const
{
    return accountKey(server, user) == m_accountKey;
}

bool NotesCache::bindAccount(const QString &server, const QString &user)
{
    const QString key = accountKey(server, user);
    if (key == m_accountKey)
        return false;

    close();
    m_accountKey = key;
    return true;
}

void NotesCache::close()
{
    if (!m_db.isValid())
        return;

    m_db.close();
    const QString name = m_db.connectionName();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(name);
}

bool NotesCache::discardAccount()
{
    // An in-memory database is dropped by closing it; there is no file.
    if (m_accountKey.isEmpty())
    {
        close();
        return true;
    }

    const QString path = databasePath();
    close();

    // A database is not always one file: SQLite keeps a write-ahead log, a
    // shared-memory file and a rollback journal beside it while it works, and
    // any of them may hold a row. None of them outlives the account.
    const QStringList sidecars = QStringList()
            << path + QStringLiteral("-wal")
            << path + QStringLiteral("-shm")
            << path + QStringLiteral("-journal");
    for (int i = 0; i < sidecars.size(); ++i)
    {
        if (QFile::exists(sidecars.at(i)) && !QFile::remove(sidecars.at(i)))
            return false;
    }

    if (QFile::exists(path) && !QFile::remove(path))
        return false;

    // What was bound is gone, so the next sign-in binds its own account
    // rather than opening this one's empty file.
    m_accountKey.clear();
    return true;
}

QString NotesCache::databasePath()
{
    // Nobody is signed in, so there is nothing to keep and no file to keep
    // it in: a cache that belongs to no account must not become a home for
    // rows waiting on one.
    if (m_accountKey.isEmpty())
        return QStringLiteral(":memory:");

    const QString dir = m_directory.isEmpty()
            ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
            : m_directory;
    QDir().mkpath(dir);
    const QString path = dir + QStringLiteral("/notes-") + m_accountKey
            + QStringLiteral(".sqlite");
    claimLegacy(dir, path);
    return path;
}

// A build from before accounts were told apart kept every note in one
// notes.sqlite. The first account opened after that keeps the file: its rows
// are that account's own, and a different account opening next finds a file
// of its own rather than those.
void NotesCache::claimLegacy(const QString &directory, const QString &path)
{
    const QString legacy = directory + QStringLiteral("/notes.sqlite");
    if (QFile::exists(path) || !QFile::exists(legacy))
        return;

    QFile::rename(legacy, path);
}

bool NotesCache::open()
{
    if (m_db.isOpen())
        return true;

    // Two caches may be open for two accounts at once, so the name carries
    // the instance as well as the number of times it has opened.
    const QString name = QStringLiteral("lappu-notes-%1-%2")
            .arg(QString::number(reinterpret_cast<quintptr>(this)))
            .arg(++m_connection);
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
    m_db.setDatabaseName(databasePath());
    if (!m_db.open())
    {
        close();
        return false;
    }

    if (migrate())
        return true;

    close();
    return false;
}

bool NotesCache::isOpen() const
{
    return m_db.isOpen();
}

bool NotesCache::migrate()
{
    QSqlQuery query(m_db);
    if (!query.exec(createSql()))
        return false;

    if (!createTagTables())
        return false;

    if (!query.exec(folderTableSql()))
        return false;

    // A table left by a build from before the queue has no room for it. The
    // next pull fills the cache again, so it can simply start over.
    if (!query.exec(QStringLiteral("SELECT dirty FROM notes LIMIT 1"))) {
        query.exec(QStringLiteral("DROP TABLE notes"));
        if (!query.exec(createSql()))
            return false;
    }

    // The mark of a create in doubt came later, under a table that is already
    // holding notes, so it is added to it rather than the table being made
    // again: an edit waiting to be sent is worth more than a cache read over.
    if (query.exec(QStringLiteral("SELECT create_mark FROM notes LIMIT 1")))
        return true;

    return query.exec(QStringLiteral("ALTER TABLE notes ADD COLUMN create_mark TEXT"));
}

bool NotesCache::createTagTables()
{
    const QStringList statements = tagTableSql();
    QSqlQuery query(m_db);
    for (int i = 0; i < statements.size(); ++i) {
        if (!query.exec(statements.at(i)))
            return false;
    }

    return true;
}

QVector<LocalNote> NotesCache::notes() const
{
    return select(QStringLiteral("deleted = 0 ORDER BY modified DESC"));
}

QVector<LocalNote> NotesCache::dirtyNotes() const
{
    return select(QStringLiteral("dirty = 1 ORDER BY modified ASC"));
}

int NotesCache::dirtyCount() const
{
    if (!isOpen())
        return 0;

    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("SELECT COUNT(*) FROM notes WHERE dirty = 1"))
            || !query.next()) {
        return 0;
    }

    return query.value(0).toInt();
}

LocalNote NotesCache::note(qint64 id) const
{
    const QVector<LocalNote> found =
            select(QStringLiteral("id = %1").arg(QString::number(id)));
    return found.isEmpty() ? LocalNote() : found.first();
}

QVector<LocalNote> NotesCache::select(const QString &where) const
{
    QVector<LocalNote> notes;
    if (!isOpen())
        return notes;

    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("SELECT ") + columns()
                    + QStringLiteral(" FROM notes WHERE ") + where))
        return notes;

    while (query.next())
        notes.append(readNote(query));

    return notes;
}

LocalNote NotesCache::readNote(const QSqlQuery &query) const
{
    LocalNote note;
    note.id = query.value(0).toLongLong();
    note.etag = query.value(1).toString();
    note.title = query.value(2).toString();
    note.content = query.value(3).toString();
    note.category = query.value(4).toString();
    note.favorite = query.value(5).toBool();
    note.readOnly = query.value(6).toBool();
    note.dirty = query.value(7).toBool();
    note.deleted = query.value(8).toBool();
    note.modified = query.value(9).toLongLong();
    note.createMark = query.value(10).toString();
    return note;
}

// The one place a note row reaches the database. It answers whether the row
// was written at all: a device with no room left, or a file gone bad, refuses
// silently otherwise, and an edit believed kept but never written is one the
// next sync cannot send either.
bool NotesCache::write(const LocalNote &note)
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO notes (") + columns()
                  + QStringLiteral(") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    query.addBindValue(note.id);
    query.addBindValue(note.etag);
    query.addBindValue(note.title);
    query.addBindValue(note.content);
    query.addBindValue(note.category);
    query.addBindValue(note.favorite);
    query.addBindValue(note.readOnly);
    query.addBindValue(note.dirty);
    query.addBindValue(note.deleted);
    query.addBindValue(note.modified);
    query.addBindValue(note.createMark);
    return query.exec();
}

bool NotesCache::upsertLocal(const LocalNote &note)
{
    if (!isOpen())
        return false;

    LocalNote owed = note;
    owed.dirty = true;
    return write(owed);
}

qint64 NotesCache::nextTempId() const
{
    if (!isOpen())
        return -1;

    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("SELECT MIN(id) FROM notes")) || !query.next())
        return -1;

    return qMin(query.value(0).toLongLong(), Q_INT64_C(0)) - 1;
}

bool NotesCache::markDeleted(qint64 id)
{
    if (!isOpen())
        return false;

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("UPDATE notes SET deleted = 1, dirty = 1 WHERE id = ?"));
    query.addBindValue(id);
    return query.exec();
}

// The edit is let go of and the row is left holding what it holds until the
// next pull writes the server's version over it. The delete goes with it: a
// note whose delete the server refused is still there to be shown.
bool NotesCache::abandonOwed(qint64 id)
{
    if (!isOpen())
        return false;

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("UPDATE notes SET dirty = 0, deleted = 0 WHERE id = ?"));
    query.addBindValue(id);
    return query.exec();
}

bool NotesCache::setEtag(qint64 id, const QString &etag)
{
    if (!isOpen())
        return false;

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("UPDATE notes SET etag = ? WHERE id = ?"));
    query.addBindValue(etag);
    query.addBindValue(id);
    return query.exec();
}

bool NotesCache::setCreateMark(qint64 id, const QString &mark)
{
    if (!isOpen())
        return false;

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("UPDATE notes SET create_mark = ? WHERE id = ?"));
    query.addBindValue(mark);
    query.addBindValue(id);
    return query.exec();
}

bool NotesCache::markClean(qint64 oldId, const LocalNote &note)
{
    LocalNote settled = note;
    settled.dirty = false;
    settled.deleted = false;
    // The server has answered for the note, so there is nothing left in doubt.
    settled.createMark.clear();
    return replace(oldId, settled);
}

// A note the server has just named, whose edit is not settled yet: the row it
// was written against is carried onto the new id, still owed, and goes out in
// the run that is already draining.
bool NotesCache::moveOwed(qint64 oldId, const LocalNote &note)
{
    LocalNote owed = note;
    owed.dirty = true;
    // The id says the server made the note, which is what the mark was for.
    owed.createMark.clear();
    return replace(oldId, owed);
}

// The row a note was written against, swapped for the row that stands under
// the id the server has given it, as one transaction: what is owed on the old
// id goes with it, and the old row goes only once the new one is written. A
// device that will not write then keeps the note under the id it had, still
// owed, rather than losing it between the two.
bool NotesCache::replace(qint64 oldId, const LocalNote &note)
{
    if (!isOpen())
        return false;

    if (oldId == note.id)
        return write(note);

    if (!m_db.transaction())
        return false;

    if (!moveOwedTags(oldId, note.id) || !write(note) || !remove(oldId)) {
        m_db.rollback();
        return false;
    }

    if (!m_db.commit()) {
        m_db.rollback();
        return false;
    }

    return true;
}

bool NotesCache::remove(qint64 id)
{
    if (!isOpen())
        return false;

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("DELETE FROM notes WHERE id = ?"));
    query.addBindValue(id);
    if (!query.exec())
        return false;

    // A note that is gone carries nothing, and owes nothing on what it used
    // to carry.
    return forgetTagsOf(id);
}

bool NotesCache::forgetTagsOf(qint64 noteId)
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("DELETE FROM note_tags WHERE note_id = ?"));
    query.addBindValue(noteId);
    if (!query.exec())
        return false;

    return clearOwedTags(noteId);
}

void NotesCache::clear()
{
    if (!isOpen())
        return;

    QSqlQuery query(m_db);
    query.exec(QStringLiteral("DELETE FROM notes"));
}

// The pull is one transaction and one answer: a write the device will not
// take leaves the cache as it stood rather than with half a pull written over
// it, and the next read asks again. A half-written pull would be worse than
// none - notes dropped from the cache by the listing that did land, notes
// left stale by the ones that did not.
bool NotesCache::applyRemote(const QVector<LocalNote> &notes)
{
    if (!isOpen())
        return false;

    if (!m_db.transaction())
        return false;

    for (int i = 0; i < notes.size(); ++i) {
        const LocalNote mine = note(notes.at(i).id);
        if (mine.id != 0 && stillOwed(mine, notes.at(i)))
            continue;

        if (!write(notes.at(i))) {
            m_db.rollback();
            return false;
        }
    }

    if (!dropMissing(notes) || !dropOrphanTags()) {
        m_db.rollback();
        return false;
    }

    if (!m_db.commit()) {
        m_db.rollback();
        return false;
    }

    return true;
}

// Tags of notes that are no longer here. A note deleted from this device
// takes its own with it, but one taken away elsewhere is only noticed by a
// pull, and tags owed on it would be offered to a server that has no such
// note to put them on.
bool NotesCache::dropOrphanTags()
{
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("DELETE FROM note_tags"
                                   " WHERE note_id NOT IN (SELECT id FROM notes)")))
        return false;

    return query.exec(QStringLiteral("DELETE FROM owed_tags"
                                     " WHERE note_id NOT IN (SELECT id FROM notes)"));
}

// Notes the server no longer lists are gone, unless they are only here so far.
bool NotesCache::dropMissing(const QVector<LocalNote> &notes)
{
    QString sql = QStringLiteral("DELETE FROM notes WHERE dirty = 0 AND deleted = 0");
    const QStringList ids = idList(notes);
    if (!ids.isEmpty())
        sql += QStringLiteral(" AND id NOT IN (") + ids.join(QStringLiteral(",")) + QLatin1Char(')');

    QSqlQuery query(m_db);
    return query.exec(sql);
}

void NotesCache::applyTags(const QVector<NoteTag> &tags, const QString &etag, bool writable)
{
    if (!isOpen())
        return;

    m_db.transaction();
    QSqlQuery query(m_db);
    query.exec(QStringLiteral("DELETE FROM tags"));
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO tags (id, path) VALUES (?, ?)"));
    for (int i = 0; i < tags.size(); ++i) {
        query.addBindValue(tags.at(i).id);
        query.addBindValue(tags.at(i).path);
        query.exec();
    }
    writeTagState(etag, writable);
    m_db.commit();
}

void NotesCache::writeTagState(const QString &etag, bool writable)
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO tag_state (id, etag, writable)"
                                 " VALUES (1, ?, ?)"));
    query.addBindValue(etag);
    query.addBindValue(writable);
    query.exec();
}

void NotesCache::applyTagLinks(const QVector<TagLink> &links)
{
    if (!isOpen())
        return;

    m_db.transaction();
    QSqlQuery query(m_db);
    query.exec(QStringLiteral("DELETE FROM note_tags"));
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO note_tags (note_id, tag_id)"
                                 " VALUES (?, ?)"));
    for (int i = 0; i < links.size(); ++i) {
        query.addBindValue(links.at(i).noteId);
        query.addBindValue(links.at(i).tagId);
        query.exec();
    }
    m_db.commit();
}

QVector<NoteTag> NotesCache::tags() const
{
    QVector<NoteTag> tags;
    if (!isOpen())
        return tags;

    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("SELECT id, path FROM tags ORDER BY path")))
        return tags;

    while (query.next()) {
        NoteTag tag;
        tag.id = query.value(0).toLongLong();
        tag.path = query.value(1).toString();
        tags.append(tag);
    }

    return tags;
}

// The listing the server last gave, in its place: a folder it no longer has
// is one no view should offer.
void NotesCache::applyFolders(const QStringList &paths)
{
    if (!isOpen())
        return;

    m_db.transaction();
    QSqlQuery query(m_db);
    query.exec(QStringLiteral("DELETE FROM folders"));
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO folders (path) VALUES (?)"));
    for (int i = 0; i < paths.size(); ++i) {
        query.addBindValue(paths.at(i));
        query.exec();
    }
    m_db.commit();
}

QStringList NotesCache::folders() const
{
    QStringList paths;
    if (!isOpen())
        return paths;

    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("SELECT path FROM folders")))
        return paths;

    while (query.next())
        paths.append(query.value(0).toString());

    return paths;
}

void NotesCache::clearFolders()
{
    if (!isOpen())
        return;

    QSqlQuery query(m_db);
    query.exec(QStringLiteral("DELETE FROM folders"));
}

QString NotesCache::tagEtag() const
{
    if (!isOpen())
        return QString();

    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("SELECT etag FROM tag_state WHERE id = 1")) || !query.next())
        return QString();

    return query.value(0).toString();
}

// A server that has never been asked is taken to be writable: the first
// change is what finds out, and the answer is kept from then on.
bool NotesCache::tagsWritable() const
{
    if (!isOpen())
        return true;

    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("SELECT writable FROM tag_state WHERE id = 1")) || !query.next())
        return true;

    return query.value(0).toBool();
}

QHash<qint64, QStringList> NotesCache::noteTags() const
{
    QHash<qint64, QStringList> carried;
    if (!isOpen())
        return carried;

    QSqlQuery query(m_db);
    if (query.exec(QStringLiteral("SELECT note_tags.note_id, tags.path FROM note_tags"
                                  " JOIN tags ON tags.id = note_tags.tag_id"
                                  " ORDER BY tags.path"))) {
        while (query.next())
            carried[query.value(0).toLongLong()].append(query.value(1).toString());
    }

    if (query.exec(QStringLiteral("SELECT note_id, paths FROM owed_tags"))) {
        while (query.next())
            carried.insert(query.value(0).toLongLong(), splitPaths(query.value(1).toString()));
    }

    return carried;
}

QStringList NotesCache::tagsOf(qint64 noteId) const
{
    if (!isOpen())
        return QStringList();

    if (owesTags(noteId))
        return owedTags(noteId);

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT tags.path FROM note_tags"
                                 " JOIN tags ON tags.id = note_tags.tag_id"
                                 " WHERE note_tags.note_id = ? ORDER BY tags.path"));
    query.addBindValue(noteId);
    QStringList paths;
    if (!query.exec())
        return paths;

    while (query.next())
        paths.append(query.value(0).toString());

    return paths;
}

bool NotesCache::setOwedTags(qint64 noteId, const QStringList &paths)
{
    if (!isOpen())
        return false;

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO owed_tags (note_id, paths)"
                                 " VALUES (?, ?)"));
    query.addBindValue(noteId);
    query.addBindValue(joinPaths(paths));
    return query.exec();
}

bool NotesCache::clearOwedTags(qint64 noteId)
{
    if (!isOpen())
        return false;

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("DELETE FROM owed_tags WHERE note_id = ?"));
    query.addBindValue(noteId);
    return query.exec();
}

// A note may owe the server no tags at all, which is not the same as owing it
// nothing: the row is what says the tags were taken off.
bool NotesCache::owesTags(qint64 noteId) const
{
    if (!isOpen())
        return false;

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT 1 FROM owed_tags WHERE note_id = ?"));
    query.addBindValue(noteId);
    return query.exec() && query.next();
}

QStringList NotesCache::owedTags(qint64 noteId) const
{
    if (!isOpen())
        return QStringList();

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT paths FROM owed_tags WHERE note_id = ?"));
    query.addBindValue(noteId);
    if (!query.exec() || !query.next())
        return QStringList();

    return splitPaths(query.value(0).toString());
}

QVector<qint64> NotesCache::notesOwingTags() const
{
    QVector<qint64> ids;
    if (!isOpen())
        return ids;

    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("SELECT note_id FROM owed_tags ORDER BY rowid")))
        return ids;

    while (query.next())
        ids.append(query.value(0).toLongLong());

    return ids;
}

// Written onto the new id before it is taken off the old, so a device that
// refuses leaves the tags owed twice rather than not at all.
bool NotesCache::moveOwedTags(qint64 oldId, qint64 newId)
{
    if (!isOpen())
        return false;

    if (oldId == newId || !owesTags(oldId))
        return true;

    const QStringList paths = owedTags(oldId);
    if (!setOwedTags(newId, paths))
        return false;

    return clearOwedTags(oldId);
}

void NotesCache::clearTags()
{
    if (!isOpen())
        return;

    QSqlQuery query(m_db);
    query.exec(QStringLiteral("DELETE FROM tags"));
    query.exec(QStringLiteral("DELETE FROM note_tags"));
    query.exec(QStringLiteral("DELETE FROM owed_tags"));
    query.exec(QStringLiteral("DELETE FROM tag_state"));
}
