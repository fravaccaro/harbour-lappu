#include "session.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QMap>
#include <QRegularExpression>
#include <QStringList>
#include <QVariantMap>

#include "notesmodel.h"
#include "sharedtext.h"

namespace
{

    // The markers that open a heading or a list item are taken off the line that
    // becomes the title, the way the server's own renderer names a note, so a
    // bullet or a task reads as the thing itself rather than "- [ ] ...".
    QString titleFromLine(QString line)
    {
        while (line.startsWith(QLatin1Char('#')))
            line.remove(0, 1);

        static const QRegularExpression marker(
            QStringLiteral("^\\s*(?:[-*+]\\s+(?:\\[[ xX]\\]\\s+)?|\\d{1,9}[.)]\\s+)"));
        line.remove(marker);
        return line.trimmed();
    }

    // A name for a note that was given none, taken from the first line that says
    // anything. The name is worked out here so the pages can show it before the
    // next pull confirms it, and it travels with the note because the v1 API keeps
    // the title it is given rather than deriving one from the content.
    QString noteTitle(const QString &content)
    {
        const QStringList lines = content.split(QLatin1Char('\n'));
        for (int i = 0; i < lines.size(); ++i)
        {
            const QString line = titleFromLine(lines.at(i).trimmed());
            if (!line.isEmpty())
                return line;
        }

        return QObject::tr("New note");
    }

    // The name the note is saved under: what the writer typed, or, when they typed
    // nothing, the first line of the body, so a note jotted down in a hurry is
    // still called something. A note that already has a name keeps it, since the
    // editor hands that name back untouched: nothing renames a note but the
    // writer, which is what keeps a name given on the server from being undone.
    QString chosenTitle(const QString &title, const QString &content)
    {
        const QString typed = title.trimmed();
        return typed.isEmpty() ? noteTitle(content) : typed;
    }

    // A note the server has never seen, which is the only kind worth offering it
    // as a new one. The server numbers its notes from one, so the temporary id a
    // note borrows until then is what tells the two apart.
    bool isLocalOnly(const LocalNote &note)
    {
        return note.id <= 0;
    }

    // What a create was offered with, fingerprinted: the fields the server takes
    // as they are given, and the stamp it adopts from the request. The title is
    // left out, being a file name the server is free to rewrite - a name it
    // already holds gains a number, and one carrying a slash is no name at all -
    // so a note whose name came back changed is still known to be the same one.
    // The listing sends these back on the note it made, which is the only way to
    // tell a create whose answer never came home from one that never arrived: the
    // API offers no key to look such a note up by, and nothing makes a repeated
    // create harmless.
    QString markOf(const LocalNote &note)
    {
        const QString said = note.content + QLatin1Char('\n') + note.category + QLatin1Char('\n') + (note.favorite ? QLatin1Char('1') : QLatin1Char('0')) + QLatin1Char('\n') + QString::number(note.modified);

        return QString::fromLatin1(QCryptographicHash::hash(said.toUtf8(),
                                                            QCryptographicHash::Sha1)
                                       .toHex());
    }

    // The edit made here as a note of its own, for when the server's version is
    // given the original note back. The version is dropped along with the id it
    // belonged to, and only the title is labelled: a marker line in the content
    // would become the name of the note on the next pull and would be sent to the
    // server as text the user never wrote.
    LocalNote forkedOnto(const LocalNote &mine, qint64 tempId)
    {
        LocalNote fork = mine;
        fork.id = tempId;
        fork.etag.clear();
        fork.title = QObject::tr("%1 (my version)").arg(mine.title);
        fork.deleted = false;
        return fork;
    }

    QVariantMap conflictRow(const QPair<LocalNote, LocalNote> &pair)
    {
        QVariantMap map;
        map.insert(QStringLiteral("noteId"), pair.first.id);
        map.insert(QStringLiteral("mineTitle"), pair.first.title);
        map.insert(QStringLiteral("mineContent"), pair.first.content);
        map.insert(QStringLiteral("mineModified"), pair.first.modified);
        map.insert(QStringLiteral("theirsTitle"), pair.second.title);
        map.insert(QStringLiteral("theirsContent"), pair.second.content);
        map.insert(QStringLiteral("theirsModified"), pair.second.modified);
        map.insert(QStringLiteral("categoryDiffers"), pair.first.category != pair.second.category);
        map.insert(QStringLiteral("favoriteDiffers"), pair.first.favorite != pair.second.favorite);
        return map;
    }

    // The two refusals that hold a note shut rather than merely going wrong the
    // once: a lock, which the user can lift, and a permission, which they have to
    // be given. Either way the note goes on being refused until something changes
    // on the server, which is what makes it worth listing rather than only saying.
    bool heldShut(int status)
    {
        return status == 403 || status == 423;
    }

    // The note named, since a refusal the user cannot place is one they cannot act
    // on. The Notes app answers 423 for a file Nextcloud has locked, after trying
    // five times itself, and a lock a user placed has no expiry, so the sentence
    // says where it has to be lifted and that nothing here needs redoing.
    QString refusalNotice(int status, const QString &title, const QString &error)
    {
        if (status == 423)
        {
            return QObject::tr("%1 is locked on the server. The change is waiting "
                               "until the file is unlocked in Nextcloud.")
                .arg(title);
        }
        if (status == 403)
            return QObject::tr("%1 is read-only on the server. The change is waiting.").arg(title);

        return error;
    }

    // What the user meant by the tags they set: a name with nothing in it is no
    // tag, and the same tag twice is one tag, whichever way either was spelled.
    // The paths are compared rather than the names, so Work/Ideas and Home/Ideas
    // are two tags as the server holds them to be.
    QStringList cleanTagPaths(const QStringList &paths)
    {
        QStringList clean;
        for (int i = 0; i < paths.size(); ++i)
        {
            const QString path = paths.at(i).trimmed();
            if (path.isEmpty() || clean.contains(path, Qt::CaseInsensitive))
                continue;

            clean.append(path);
        }

        clean.sort(Qt::CaseInsensitive);
        return clean;
    }

    QVariantMap tagRow(const QString &path, int count)
    {
        QVariantMap map;
        map.insert(QStringLiteral("path"), path);
        map.insert(QStringLiteral("count"), count);
        return map;
    }

    // One version as the pages read it. The text travels with the row: it came
    // with the listing, so reading a version asks the server nothing.
    QVariantMap versionRow(const NoteVersion &version)
    {
        QVariantMap map;
        map.insert(QStringLiteral("timestamp"), version.timestamp);
        map.insert(QStringLiteral("text"), version.text);
        return map;
    }

    // A deleted note as the pages read it. Where it was is carried as well as
    // shown: it is half of what a restore names the note by.
    QVariantMap trashedRow(const TrashedNote &note)
    {
        QVariantMap map;
        map.insert(QStringLiteral("title"), note.title);
        map.insert(QStringLiteral("originalLocation"), note.originalLocation);
        map.insert(QStringLiteral("subFolderPath"), note.subFolderPath);
        map.insert(QStringLiteral("deleted"), note.deleted);
        return map;
    }

    QVariantMap lockedRow(const LocalNote &note, int status)
    {
        QVariantMap map;
        map.insert(QStringLiteral("noteId"), note.id);
        map.insert(QStringLiteral("title"), note.title);
        map.insert(QStringLiteral("modified"), note.modified);
        map.insert(QStringLiteral("reason"),
                   status == 403 ? QStringLiteral("readOnly") : QStringLiteral("locked"));
        return map;
    }

}

Session::Session(Config *config, NotesModel *notes, QObject *parent)
    : QObject(parent), m_config(config), m_notes(notes), m_busy(false), m_pullAfter(false), m_reconciling(false), m_announce(false), m_owedWhileBusy(false), m_pushed(0), m_syncedOnStart(false), m_qownNotes(false), m_tagsAvailable(false), m_tagRequest(false), m_tagNoteInFlight(0), m_tagRetried(false), m_tagSettled(0), m_trashAvailable(false), m_trashBusy(false), m_versionsAvailable(false), m_versionsNote(0), m_versionsWanted(0), m_versionsAsked(0), m_versionsBusy(false), m_probeAnswered(false), m_syncWhenProbed(false), m_owedWhileProbing(false)
{
    m_syncTimer.setSingleShot(false);
    connect(&m_syncTimer, &QTimer::timeout, this, &Session::sync);
    connect(&m_login, &LoginFlow::loginUrlReady, this, &Session::onLoginUrl);
    connect(&m_login, &LoginFlow::finished, this, &Session::onLoggedIn);
    connect(&m_login, &LoginFlow::failed, this, &Session::onLoginFailed);
    connect(&m_api, &NotesApi::notesReady, this, &Session::onNotesReady);
    connect(&m_api, &NotesApi::created, this, &Session::onCreated);
    connect(&m_api, &NotesApi::updated, this, &Session::onUpdated);
    connect(&m_api, &NotesApi::deleted, this, &Session::onDeleted);
    connect(&m_api, &NotesApi::failed, this, &Session::onApiFailed);
    connect(&m_api, &NotesApi::unauthorized, this, &Session::onUnauthorized);
    connect(&m_api, &NotesApi::conflicted, this, &Session::onConflict);
    connect(&m_api, &NotesApi::refused, this, &Session::onRefused);
    connect(&m_qown, &QownNotesApi::probed, this, &Session::onProbed);
    connect(&m_qown, &QownNotesApi::unauthorized, this, &Session::onUnauthorized);
    connect(&m_qown, &QownNotesApi::tagsReady, this, &Session::onTagsReady);
    connect(&m_qown, &QownNotesApi::tagLinksReady, this, &Session::onTagLinksReady);
    connect(&m_qown, &QownNotesApi::noteTagsSet, this, &Session::onNoteTagsSet);
    connect(&m_qown, &QownNotesApi::noteTagsStale, this, &Session::onNoteTagsStale);
    connect(&m_qown, &QownNotesApi::tagsFailed, this, &Session::onTagsFailed);
    connect(&m_qown, &QownNotesApi::trashReady, this, &Session::onTrashReady);
    connect(&m_qown, &QownNotesApi::trashRestored, this, &Session::onTrashRestored);
    connect(&m_qown, &QownNotesApi::trashFailed, this, &Session::onTrashFailed);
    connect(&m_qown, &QownNotesApi::foldersReady, this, &Session::onFoldersReady);
    connect(&m_qown, &QownNotesApi::versionsReady, this, &Session::onVersionsReady);
    connect(&m_qown, &QownNotesApi::versionsFailed, this, &Session::onVersionsFailed);
    connect(m_notes, &NotesModel::changed, this, &Session::notesChanged);
    connect(m_config, &Config::readyChanged, this, &Session::readyChanged);
    connect(m_config, &Config::configuredChanged, this, &Session::onConfiguredChanged);
    connect(m_config, &Config::secretsErrorChanged, this, &Session::secretsErrorChanged);
    connect(m_config, &Config::serverUrlChanged, this, &Session::serverUrlChanged);
    connect(m_config, &Config::usernameChanged, this, &Session::usernameChanged);
    connect(m_config, &Config::ignoreSslErrorsChanged, this, &Session::ignoreSslErrorsChanged);
    connect(m_config, &Config::serverUrlChanged, this, &Session::applyApiSettings);
    connect(m_config, &Config::usernameChanged, this, &Session::applyApiSettings);
    connect(m_config, &Config::passwordChanged, this, &Session::applyApiSettings);
    connect(m_config, &Config::ignoreSslErrorsChanged, this, &Session::applyApiSettings);
    connect(m_config, &Config::syncOnStartChanged, this, &Session::syncOnStartChanged);
    connect(m_config, &Config::syncIntervalChanged, this, &Session::syncIntervalChanged);
    connect(m_config, &Config::syncAfterPushChanged, this, &Session::syncAfterPushChanged);
    connect(m_config, &Config::coverNoteIdChanged, this, &Session::coverNoteIdChanged);
    connect(m_config, &Config::sortModeChanged, this, &Session::sortModeChanged);
    connect(m_config, &Config::viewModeChanged, this, &Session::viewModeChanged);
    connect(m_config, &Config::syncIntervalChanged, this, &Session::applySyncTimer);
    connect(m_config, &Config::readyChanged, this, &Session::syncIfStartupWanted);
    // The config knows the server and the user before the password has been
    // read, so the cache can be bound to the account it belongs to at once.
    // A build from before accounts were told apart keeps its file under the
    // account that is signed in when it is first opened.
    m_cache.bindAccount(m_config->serverUrl(), m_config->username());
    m_cache.open();
    if (m_config->isReady() && m_config->isConfigured())
        applyCredentials();

    applySyncTimer();
    syncIfStartupWanted();
}

bool Session::isReady() const
{
    return m_config->isReady();
}

bool Session::isConfigured() const
{
    return m_config->isConfigured();
}

QString Session::secretsError() const
{
    return m_config->secretsError();
}

QString Session::serverUrl() const
{
    return m_config->serverUrl();
}

QString Session::username() const
{
    return m_config->username();
}

bool Session::ignoreSslErrors() const
{
    return m_config->ignoreSslErrors();
}

void Session::setIgnoreSslErrors(bool ignore)
{
    m_config->setIgnoreSslErrors(ignore);
}

bool Session::syncOnStart() const
{
    return m_config->syncOnStart();
}

void Session::setSyncOnStart(bool enabled)
{
    m_config->setSyncOnStart(enabled);
}

int Session::syncInterval() const
{
    return m_config->syncInterval();
}

void Session::setSyncInterval(int minutes)
{
    m_config->setSyncInterval(minutes);
}

bool Session::syncAfterPush() const
{
    return m_config->syncAfterPush();
}

void Session::setSyncAfterPush(bool enabled)
{
    m_config->setSyncAfterPush(enabled);
}

int Session::coverNoteId() const
{
    return m_config->coverNoteId();
}

void Session::setCoverNoteId(int id)
{
    m_config->setCoverNoteId(id);
}

QString Session::sortMode() const
{
    return m_config->sortMode();
}

void Session::setSortMode(const QString &mode)
{
    m_config->setSortMode(mode);
}

QString Session::viewMode() const
{
    return m_config->viewMode();
}

void Session::setViewMode(const QString &mode)
{
    m_config->setViewMode(mode);
}

void Session::setBusy(bool busy)
{
    if (busy == m_busy)
        return;

    m_busy = busy;
    emit busyChanged();
}

void Session::setError(const QString &error)
{
    if (error == m_error)
        return;

    m_error = error;
    emit errorMessageChanged();
}

// The cache answers first, so the pages show the notes from the last pull
// while the server is still being asked.
void Session::reloadModels()
{
    m_notes->setNotes(m_cache.notes());
    // A note that owes the server nothing is not being held back by it.
    pruneLocked();
}

void Session::applyApiSettings()
{
    m_api.setServer(m_config->serverUrl());
    m_api.setCredentials(m_config->username(), m_config->password());
    m_api.setIgnoreSslErrors(m_config->ignoreSslErrors());
    m_qown.setServer(m_config->serverUrl());
    m_qown.setCredentials(m_config->username(), m_config->password());
    m_qown.setIgnoreSslErrors(m_config->ignoreSslErrors());
}

void Session::setQownNotes(bool present)
{
    if (present == m_qownNotes)
        return;

    m_qownNotes = present;
    emit qownNotesChanged();
}

// The probe leaves m_busy alone, so a server that never answers it cannot
// leave every later sync() returning at that guard; what waits on it waits on
// m_probeAnswered instead.
void Session::probeServer()
{
    m_probeAnswered = false;
    m_qown.probe();
}

// A server carrying the QOwnNotes app serves the same Notes API under the
// path it publishes, so the notes go there and nothing else about them
// changes. Without the app they go to the Notes app's own path.
void Session::onProbed(const ServerApps &apps)
{
    setQownNotes(apps.present);
    setTagsAvailable(apps.present && apps.tags);
    setTrashAvailable(apps.present && apps.trash);
    setVersionsAvailable(apps.present && apps.versions);
    m_api.setNotesRoot(apps.present ? apps.apiBase : QString());
    m_probeAnswered = true;
    flushProbeWaiters();
    refreshTags();
    refreshFolders();
}

void Session::setTagsAvailable(bool available)
{
    if (available == m_tagsAvailable)
        return;

    m_tagsAvailable = available;
    emit tagsAvailableChanged();
    emit tagsChanged();
}

// A server with no trash has no listing either, so the one last read goes
// with the flag rather than outliving the server it came from.
void Session::setTrashAvailable(bool available)
{
    if (available == m_trashAvailable)
        return;

    m_trashAvailable = available;
    if (!available && !m_trash.isEmpty())
    {
        m_trash.clear();
        emit trashChanged();
    }

    emit trashAvailableChanged();
}

void Session::setTrashBusy(bool busy)
{
    if (busy == m_trashBusy)
        return;

    m_trashBusy = busy;
    emit trashBusyChanged();
}

// A server keeping no history has none to hold here either, so what was read
// of one goes with the flag.
void Session::setVersionsAvailable(bool available)
{
    if (available == m_versionsAvailable)
        return;

    m_versionsAvailable = available;
    if (!available)
        forgetVersions();

    emit versionsAvailableChanged();
}

void Session::setVersionsBusy(bool busy)
{
    if (busy == m_versionsBusy)
        return;

    m_versionsBusy = busy;
    emit versionsBusyChanged();
}

// A sync carries what is owed with it, so one that was waiting answers for a
// push that was waiting too.
void Session::flushProbeWaiters()
{
    const bool wanted = m_syncWhenProbed;
    const bool owed = m_owedWhileProbing;
    m_syncWhenProbed = false;
    m_owedWhileProbing = false;
    if (wanted)
        sync();
    else if (owed)
        pushDirty();
}

// Everything here that is the server's rather than the device's: the request
// in flight, what was waiting on it, the questions a refusal asked and the
// listings that were read. Called when a password is refused, an account is
// left and a different account signs in, which are the three ways the account
// on the other side stops being the one these belong to. The cache is not
// emptied: what is owed stays owed to the account that made it.
void Session::forgetServerState()
{
    m_pending.clear();
    m_inFlight = LocalNote();
    m_pullAfter = false;
    m_reconciling = false;
    m_announce = false;
    m_owedWhileBusy = false;
    m_pushed = 0;
    m_syncedOnStart = false;
    setBusy(false);

    m_conflicts.clear();
    emit conflictsChanged();
    m_locked.clear();
    emit lockedChanged();

    m_tagRequest = false;
    m_tagNoteInFlight = 0;
    m_tagRetried = false;
    m_tagSettled = 0;
    m_tagsSent.clear();
    setTagsAvailable(false);

    m_trash.clear();
    m_restoring = TrashedNote();
    setTrashAvailable(false);
    setTrashBusy(false);
    emit trashChanged();

    m_versionsWanted = 0;
    m_versionsAsked = 0;
    setVersionsAvailable(false);
    setVersionsBusy(false);
    forgetVersions();

    setQownNotes(false);
    m_probeAnswered = false;
    m_syncWhenProbed = false;
    m_owedWhileProbing = false;
}

// A sign-in may name another account than the one whose password was
// refused, and nothing one account owes may be offered to another. The cache
// is bound before the credentials are applied, so the push that follows a
// sign-in reads only the rows of the account that has just signed in. The
// account being left keeps its own database, pending changes included, for
// whenever it signs in again; nothing of it is uploaded or deleted here.
bool Session::adoptAccount(const QString &server, const QString &user)
{
    if (m_cache.belongsTo(server, user) && m_cache.isOpen())
        return false;

    // Whatever the account being left was asked is let go of first, so no
    // answer about it can be taken for the next account's.
    m_api.abandon();
    m_qown.abandon();
    // The cache is bound before its state is forgotten, so the pages that
    // read it are told about the new account's empty store rather than the
    // one that has just left.
    m_cache.bindAccount(server, user);
    m_cache.open();
    forgetServerState();
    // The pin belongs to the account it was set in; a note of another
    // account's carrying the same id is not the one the user pinned.
    m_config->setCoverNoteId(0);
    reloadModels();
    emit tagsChanged();
    emit foldersChanged();
    return true;
}

// The probe goes out as soon as the account is known, since its answer is
// what says where the notes themselves are to be asked for.
void Session::applyCredentials()
{
    // A server or user changed without a fresh sign-in still names an
    // account, and the cache follows it rather than lending one account's
    // notes to another.
    adoptAccount(m_config->serverUrl(), m_config->username());
    applyApiSettings();
    probeServer();
    reloadModels();
    applySyncTimer();
    pushDirty();
}

// Only while the app is running: Sailfish wakes nothing on its own for this.
void Session::applySyncTimer()
{
    const int minutes = m_config->syncInterval();
    if (minutes <= 0 || !m_config->isConfigured())
    {
        m_syncTimer.stop();
        return;
    }

    m_syncTimer.setInterval(minutes * 60 * 1000);
    m_syncTimer.start();
}

void Session::syncIfStartupWanted()
{
    if (m_syncedOnStart || !m_config->isReady() || !m_config->isConfigured())
        return;
    if (!m_config->syncOnStart())
        return;

    m_syncedOnStart = true;
    sync();
}

void Session::onConfiguredChanged()
{
    emit configuredChanged();
    if (!m_config->isConfigured())
        return;

    applyCredentials();
    syncIfStartupWanted();
}

void Session::startLogin(const QString &serverUrl)
{
    setError(QString());
    setBusy(true);
    m_config->setServerUrl(serverUrl);
    m_login.start(serverUrl, m_config->ignoreSslErrors());
}

void Session::cancelLogin()
{
    m_login.cancel();
    setBusy(false);
    if (!m_loginUrl.isEmpty())
    {
        m_loginUrl.clear();
        emit loginUrlChanged();
    }
}

// How much there is to lose by leaving: every note the server has not been
// told about, a change and a delete alike. Asked by the page that offers the
// way out of an account, since the account and its notes go together.
int Session::owedCount() const
{
    return m_cache.dirtyCount();
}

void Session::logout()
{
    // Everything the phone is holding goes with the account, including the
    // changes and the questions the server has never seen: the page before
    // this one is where that is said, and `owedCount` is what it counts.
    cancelLogin();
    // Whatever the server was being asked is no longer wanted, and an answer
    // arriving afterwards would write about the account that has just left
    // into a cache emptied for the next one. It is let go of before anything
    // is cleared, so nothing can land in between.
    m_api.abandon();
    m_qown.abandon();
    m_syncTimer.stop();
    // The notes, the tags and the folders are this account's, and leaving
    // drops them from the device. The database file goes whole rather than
    // being emptied: a DELETE leaves the text of a deleted note in SQLite's
    // free pages, and signing out is the one act that says nothing of the
    // account stays. Other accounts' files are not touched.
    const bool discarded = m_cache.discardAccount();
    if (!discarded)
    {
        // The file would not go, so it is emptied instead: what the pages can
        // read must not outlive the account even when the device refuses the
        // deletion.
        m_cache.open();
        m_cache.clear();
        m_cache.clearTags();
        m_cache.clearFolders();
    }
    // The local side of a pair was one of the rows just dropped, so there is
    // nothing left for an answer to settle, and nothing left owed for the
    // server to be holding shut. The probe was abandoned above, and anything
    // waiting on it belonged to the account that has just left.
    forgetServerState();
    m_config->clearCredentials();
    m_config->setCoverNoteId(0);
    reloadModels();
    emit tagsChanged();
    emit foldersChanged();
    if (!discarded)
        emit notice(tr("Couldn't delete the notes from this device."));
    m_api.setNotesRoot(QString());
}

void Session::reloadSecrets()
{
    m_config->reloadSecrets();
}

// What was written here goes first, so a note edited on the phone is the one
// that stands once the pull arrives.
void Session::sync()
{
    if (!m_config->isConfigured() || m_busy)
        return;

    // Which app the notes are served by is not settled yet, and a request
    // sent to the wrong one would fail over something the server is about to
    // say. The run waits for the answer rather than being dropped.
    if (!m_probeAnswered)
    {
        m_syncWhenProbed = true;
        return;
    }

    setError(QString());
    m_pullAfter = true;
    m_announce = true;
    m_owedWhileBusy = false;
    m_pushed = 0;
    m_pending = m_cache.dirtyNotes();
    setBusy(true);
    pushNext();
}

// Owed edits are offered as soon as they are made, but a server that cannot be
// reached is not worth saying anything about: the note keeps waiting.
void Session::pushDirty()
{
    if (!m_config->isConfigured())
        return;

    if (!m_probeAnswered)
    {
        m_owedWhileProbing = true;
        return;
    }

    // The run going out took its queue when it started, so this note is not
    // in it. It is written down instead and sent once that run ends.
    if (m_busy)
    {
        m_owedWhileBusy = true;
        return;
    }

    m_pending = m_cache.dirtyNotes();
    if (m_pending.isEmpty())
        return;

    m_pullAfter = false;
    m_announce = false;
    m_owedWhileBusy = false;
    m_pushed = 0;
    setBusy(true);
    pushNext();
}

void Session::flushOwed()
{
    if (!m_owedWhileBusy)
        return;

    m_owedWhileBusy = false;
    pushDirty();
}

void Session::pushNext()
{
    const LocalNote note = takeNextOwed();
    // Kept so the answer can be told from the row it was made from: the user
    // may write to that row again before the answer arrives.
    m_inFlight = note;
    if (note.id == 0)
    {
        queueDrained();
        return;
    }

    if (note.deleted)
    {
        if (!isLocalOnly(note))
        {
            m_api.deleteNote(note.id);
            return;
        }

        // A delete of a note the server may have made all the same: there is
        // an id to delete only once the listing has said which note it is.
        if (!note.createMark.isEmpty())
        {
            m_pending.prepend(note);
            reconcile();
            return;
        }

        // A note the server never had has nothing to delete there.
        m_cache.remove(note.id);
        pushNext();
        return;
    }

    if (!isLocalOnly(note))
    {
        m_api.updateNote(note);
        return;
    }

    // A create that was offered once and whose answer never came back may
    // already have been made. The server's own listing is the only thing that
    // says so, and it is read before the note is offered a second time: the
    // API takes no key that would make the same create harmless to repeat.
    if (!note.createMark.isEmpty())
    {
        m_pending.prepend(note);
        reconcile();
        return;
    }

    // The row says what is about to be offered before it goes, so an answer
    // lost on the way home - or an app closed while it travelled - is not
    // taken for a create that never happened.
    if (!m_cache.setCreateMark(note.id, markOf(note)))
        reportUnwritable();

    m_api.createNote(note);
}

// The run is held while the server says what it holds. The queue is taken
// again from the cache when the answer arrives, since a note the listing
// settles is no longer owed and one it does not is sent after all.
void Session::reconcile()
{
    m_reconciling = true;
    fetchNotes();
}

// A create whose answer never came home, told apart by the listing: a note
// carrying the mark it was offered with is a note the server made of it, and
// is adopted instead of being made again. A draft the listing does not carry
// was never created, so its mark goes and the next run sends it - this time
// as a note whose fate the server is known not to have settled behind our
// back.
void Session::reconcileDoubtful(const QVector<LocalNote> &notes)
{
    const QVector<LocalNote> owed = m_cache.dirtyNotes();
    for (int i = 0; i < owed.size(); ++i)
    {
        const LocalNote draft = owed.at(i);
        if (draft.createMark.isEmpty() || !isLocalOnly(draft))
            continue;

        int copies = 0;
        const LocalNote created = createdNoteOf(draft, notes, &copies);
        if (created.id == 0)
        {
            // Deleted here while the create was in doubt, and never made:
            // there is nothing left on either side to keep.
            if (draft.deleted)
                m_cache.remove(draft.id);
            else
                m_cache.setCreateMark(draft.id, QString());
            continue;
        }

        adoptCreated(draft, created);
        // A create repeated by the transport, which resends a request whose
        // answer it never saw, leaves the copies it made behind. Nothing here
        // can tell one of them from a note the user made of their own, so
        // they are left where they are and said, rather than deleted on a
        // guess.
        if (copies > 1)
        {
            emit notice(tr("%1 has duplicate copies on the server. Extra copies can be deleted.").arg(created.title));
        }
    }
}

// The note the server made of the draft: the oldest of the copies it holds of
// what was offered, at the moment it was stamped. Copies are told apart by
// nothing here, so the first is taken as the note and the rest are left to
// the user.
LocalNote Session::createdNoteOf(const LocalNote &draft, const QVector<LocalNote> &notes,
                                 int *copies) const
{
    LocalNote found;
    *copies = 0;
    for (int i = 0; i < notes.size(); ++i)
    {
        if (markOf(notes.at(i)) != draft.createMark)
            continue;

        ++(*copies);
        if (found.id == 0 || notes.at(i).id < found.id)
            found = notes.at(i);
    }

    return found;
}

// The note the server made of the draft, taken as the note itself: settled
// where the row still says what was sent, and left owed where the user has
// written to it since, so the newer text goes out as an edit rather than as a
// second note. A draft deleted here while its fate was unknown is marked
// deleted under the id it was given, which is the note the next delete names.
void Session::adoptCreated(const LocalNote &draft, const LocalNote &created)
{
    const LocalNote row = m_cache.note(draft.id);
    if (row.id == 0)
        return;

    if (!row.deleted && sameNote(row, created))
    {
        m_cache.markClean(row.id, created);
        return;
    }

    LocalNote owed = row;
    owed.id = created.id;
    owed.etag = created.etag;
    if (!m_cache.moveOwed(row.id, owed))
        reportUnwritable();
}

// A note waiting for the user to say which version to keep is passed over:
// offering it again would only earn the same refusal and leave the answer
// being waited for twice. An id of 0 is nothing left to send.
LocalNote Session::takeNextOwed()
{
    while (!m_pending.isEmpty())
    {
        const LocalNote note = m_pending.takeFirst();
        if (indexOfConflict(note.id) < 0)
            return note;
    }

    return LocalNote();
}

void Session::queueDrained()
{
    const bool pull = m_pullAfter || (m_pushed > 0 && m_config->syncAfterPush());
    m_pullAfter = false;
    if (pull)
    {
        fetchNotes();
        return;
    }

    setBusy(false);
    reloadModels();
    flushOwed();
}

void Session::fetchNotes()
{
    setBusy(true);
    m_api.fetchNotes();
}

void Session::onNotesReady(const QVector<LocalNote> &notes)
{
    // A pull the device could not write is left for the next one rather than
    // said here: it is the server's own listing, the cache it rolled back to
    // is what was there before, and a device with no room would make a
    // message of every refresh. What the user's own writes meet is said at
    // the edit, where it explains itself. What the listing *did* carry is
    // what says whether a create whose answer was lost was made after all,
    // which is only worth reading where the writing is known to have landed.
    const bool took = m_cache.applyRemote(notes);
    if (took)
        reconcileDoubtful(notes);

    reloadModels();

    // A listing read for a note in doubt answers only that: the run it
    // interrupted is still going out, and the queue is taken again since what
    // the listing settled is no longer owed. A listing the device would not
    // take settles nothing, so the run ends rather than asking for it again.
    if (m_reconciling)
    {
        m_reconciling = false;
        if (!took)
        {
            setBusy(false);
            return;
        }

        m_pending = m_cache.dirtyNotes();
        pushNext();
        return;
    }

    setBusy(false);
    // The wait counts from the last sync rather than from when it was asked for.
    if (m_syncTimer.isActive())
        m_syncTimer.start();

    flushOwed();
    // The tags live beside the notes rather than in them, so a pull of the
    // notes is not one of the tags. They follow it on a client of their own,
    // as the folders do: a pull names no folder that holds no note.
    refreshTags();
    refreshFolders();
}

void Session::onCreated(qint64 localId, const LocalNote &note)
{
    ++m_pushed;
    const bool recorded = settleWritten(note);
    // The note the cover points at has just been given its server id. Both
    // ways of taking the answer leave the row under that id.
    if (m_config->coverNoteId() == localId)
        m_config->setCoverNoteId(note.id);

    reloadModels();
    // Tags given to the note before the server had named it are owed on the
    // id it has just been given, and can go out now that there is one. A row
    // the cache would not take has not been given it yet, and keeps them.
    if (recorded)
        m_cache.moveOwedTags(localId, note.id);
    pushOwedTags();
    pushNext();
}

void Session::onUpdated(const LocalNote &note)
{
    ++m_pushed;
    settleWritten(note);
    reloadModels();
    pushNext();
}

// A delete the user asked for is simply done. A note the server says it no
// longer has, while an edit of the user's was still waiting on it, is another
// thing altogether: the note is gone, but the change is theirs and was never
// offered to anybody, so it starts again as a note the server has never seen
// rather than going down with the one it was made on.
void Session::onDeleted(qint64 id)
{
    ++m_pushed;
    const LocalNote mine = m_cache.note(id);
    // The row goes only once what replaces it is written: restartOwed() moves
    // the edit onto an id of its own in one write, so a device that will not
    // take it leaves the change where it was rather than losing it between
    // the two.
    if (!mine.deleted && mine.dirty)
        restartOwed(mine);
    else
        m_cache.remove(id);

    reloadModels();
    pushNext();
}

bool Session::settleWritten(const LocalNote &saved)
{
    const LocalNote now = m_cache.note(m_inFlight.id);
    // A row written to again while the answer travelled: settling it against
    // the server's echo would throw that newer edit away and, worse, clear the
    // very mark that was to send it. A delete made meanwhile counts the same,
    // since settling would unmark it.
    const bool writtenAgain = now.id != 0 && (now.deleted || !sameNote(now, m_inFlight));
    if (writtenAgain)
        return keepOwedOver(saved);

    if (m_cache.markClean(m_inFlight.id, saved))
        return true;

    reportUnwritable();
    return false;
}

// The server's id and version are adopted so the next run writes over what
// this one just wrote, rather than being refused for holding an older version
// or starting a second copy of a note that now exists. The row it was written
// against is replaced rather than dropped and written again, so a device that
// will not take the new one keeps the edit where it is.
bool Session::keepOwedOver(const LocalNote &saved)
{
    LocalNote owed = m_cache.note(m_inFlight.id);
    const qint64 writtenUnder = owed.id;
    owed.id = saved.id;
    owed.etag = saved.etag;
    if (m_cache.moveOwed(writtenUnder, owed))
        return true;

    reportUnwritable();
    return false;
}

void Session::restartOwed(const LocalNote &mine)
{
    LocalNote fresh = mine;
    // A note the server has never seen, which is what this edit has become:
    // no id of its own to be refused over, and no version to match against.
    fresh.id = m_cache.nextTempId();
    fresh.etag.clear();
    fresh.deleted = false;
    // The row the edit was made on goes as this one arrives, in one write.
    if (!m_cache.moveOwed(mine.id, fresh))
    {
        reportUnwritable();
        return;
    }

    // It goes out in this run, as the new note it now is.
    m_pending.append(fresh);
    if (m_config->coverNoteId() == mine.id)
        m_config->setCoverNoteId(fresh.id);

    emit notice(tr("%1 was deleted on the server. The change made here is kept "
                   "as a new note.")
                    .arg(mine.title));
}

// A refused write is not a failure: the server answered, and answered well,
// so the rest of what is owed still goes out. m_pushed is left alone, since
// nothing was pushed.
void Session::onConflict(const LocalNote &remote)
{
    const LocalNote mine = m_cache.note(remote.id);
    // Gone, or settled while the answer was travelling: a stale refusal with
    // nothing left to argue about.
    if (mine.id == 0 || !mine.dirty)
    {
        pushNext();
        return;
    }

    // Deleted here. The note stays owed as it is, and the delete the next run
    // sends carries no version for the server to refuse.
    if (mine.deleted)
    {
        pushNext();
        return;
    }

    // The refusal is proof the server holds something this device has not
    // read, which is the one place the feature weakens queueDrained()'s rule
    // that a run which pushed nothing does not pull. It stays bounded at one
    // pull per run, and a pull has no version to be refused over.
    m_pullAfter = true;
    settleOrAsk(mine, remote);
    pushNext();
}

// Both sides arrived at the same note, so nothing is lost by taking the
// server's word for it and nothing is worth saying about it either.
void Session::settleOrAsk(const LocalNote &mine, const LocalNote &theirs)
{
    if (sameNote(mine, theirs))
    {
        m_cache.markClean(mine.id, theirs);
        reloadModels();
        return;
    }

    m_conflicts.append(qMakePair(mine, theirs));
    emit conflictsChanged();
    // Said whether or not the sync was asked for: a note that stopped being
    // sent, and a page that appeared to settle it, both need a reason.
    emit notice(tr("%1 changed on the server as well. Choose which version to keep.")
                    .arg(theirs.title));
}

int Session::indexOfConflict(qint64 noteId) const
{
    for (int i = 0; i < m_conflicts.size(); ++i)
    {
        if (m_conflicts.at(i).first.id == noteId)
            return i;
    }

    return -1;
}

// Takes the pair out of the list, so an answer settles a note once and the
// next sync is free to offer it again.
bool Session::takeConflict(qint64 noteId, QPair<LocalNote, LocalNote> *pair)
{
    const int at = indexOfConflict(noteId);
    if (at < 0)
        return false;

    *pair = m_conflicts.at(at);
    m_conflicts.remove(at);
    return true;
}

QVariantList Session::conflicts() const
{
    QVariantList list;
    list.reserve(m_conflicts.size());
    for (int i = 0; i < m_conflicts.size(); ++i)
        list.append(conflictRow(m_conflicts.at(i)));

    return list;
}

// The row stays dirty and takes on the version the server answered with, so
// what goes out is a conditional write again rather than one that overwrites
// whatever is there by then.
void Session::resolveKeepMine(int noteId)
{
    QPair<LocalNote, LocalNote> pair;
    if (!takeConflict(noteId, &pair))
        return;

    emit conflictsChanged();
    // A device that will not take the version leaves the row as it was and
    // the answer standing: the next refusal asks the same question again.
    if (!m_cache.setEtag(pair.first.id, pair.second.etag))
    {
        reportUnwritable();
        return;
    }

    // An answer given while the rest of the run is still going out stops at
    // pushDirty()'s own busy guard. Nothing is lost by that: the row is dirty
    // and now carries the version the server asked for, so the next sync
    // sends it, and the pull this run earned leaves a dirty row alone.
    pushDirty();
}

void Session::resolveKeepTheirs(int noteId)
{
    QPair<LocalNote, LocalNote> pair;
    if (!takeConflict(noteId, &pair))
        return;

    emit conflictsChanged();
    // A row the device would not write stays owed, with the text written here
    // still on it: the next run earns the same refusal and asks again.
    if (!m_cache.markClean(noteId, pair.second))
    {
        reportUnwritable();
        return;
    }

    reloadModels();
}

// The cover keeps its pin on the original id: that is the note the user
// pinned, and the server's version is the one that goes on carrying it.
void Session::resolveKeepBoth(int noteId)
{
    QPair<LocalNote, LocalNote> pair;
    if (!takeConflict(noteId, &pair))
        return;

    // The note may have been written to again while the question went
    // unanswered, and it is that text the user means by their version.
    const LocalNote mine = m_cache.note(noteId);
    const LocalNote fork = forkedOnto(mine.id != 0 && !mine.deleted ? mine : pair.first,
                                      m_cache.nextTempId());
    // The fork is written before the original is settled: a device that will
    // not take it then leaves both texts where they were rather than keeping
    // one of them and forgetting the other.
    if (!m_cache.upsertLocal(fork))
    {
        emit conflictsChanged();
        reportUnwritable();
        return;
    }

    // Written to the cache rather than through store(), which would push as
    // well and so re-enter a queue that may still be draining.
    const bool original = m_cache.markClean(noteId, pair.second);
    // The fork borrows a negative id, so it goes out as a new note, and a
    // note the server has never seen has no version to be refused over.
    m_pending.append(fork);
    reloadModels();
    emit conflictsChanged();
    if (!original)
    {
        reportUnwritable();
        return;
    }

    // With a run still draining this stops at the busy guard, the queue it
    // was just added to being the one that carries it; with nothing in
    // flight it starts a run and finds the same row in the cache.
    pushDirty();
}

// A write the server refused by status says nothing against the server itself,
// so the run carries on as it does after a conflict: the note stays owed, the
// next one owed is offered, and nothing is thrown away. A locked note is the
// ordinary reason, and a lock a user placed is held until it is lifted on the
// server, so the row waits however long that takes rather than being retried
// into anything: there is nothing the app could do about it from here, and a
// file nobody can write is also a file nobody can change, so the edit kept
// waiting hides no version of the note but the one it was made from.
//
// The reason is always said, unlike a server that could not be reached: the
// edit was the user's own, and a tick that did not land is worth knowing about
// whether or not the sync was asked for. It goes out on notice() for the
// reason a conflict does - errorMessage would hold back the second of two
// identical refusals, which is exactly what ticking a box on a locked note
// twice would earn.
void Session::onRefused(int status, const QString &error)
{
    rememberLocked(status);
    emit notice(refusalNotice(status, m_inFlight.title, error));
    pushNext();
}

// The note that was sent is the one that was refused, which is how a refusal
// comes by a name at all: NotesApi knows the status and nothing else.
void Session::rememberLocked(int status)
{
    if (!heldShut(status) || m_inFlight.id == 0)
        return;

    const int at = indexOfLocked(m_inFlight.id);
    const QPair<qint64, int> held = qMakePair(m_inFlight.id, status);
    if (at >= 0)
    {
        if (m_locked.at(at) == held)
            return;

        m_locked[at] = held;
    }
    else
    {
        m_locked.append(held);
    }
    emit lockedChanged();
}

// Called wherever the models are reloaded, so one rule stands for every way a
// note stops being held: the write landed, the change was discarded, the note
// was deleted. A row that owes the server nothing is a row nothing is keeping
// from it.
void Session::pruneLocked()
{
    const int was = m_locked.size();
    for (int i = m_locked.size() - 1; i >= 0; --i)
    {
        const LocalNote note = m_cache.note(m_locked.at(i).first);
        if (note.id == 0 || !(note.dirty || note.deleted))
            m_locked.remove(i);
    }

    if (m_locked.size() != was)
        emit lockedChanged();
}

int Session::indexOfLocked(qint64 noteId) const
{
    for (int i = 0; i < m_locked.size(); ++i)
    {
        if (m_locked.at(i).first == noteId)
            return i;
    }

    return -1;
}

QVariantList Session::lockedNotes() const
{
    QVariantList list;
    list.reserve(m_locked.size());
    for (int i = 0; i < m_locked.size(); ++i)
        list.append(lockedRow(m_cache.note(m_locked.at(i).first), m_locked.at(i).second));

    return list;
}

void Session::refreshTags()
{
    if (!m_tagsAvailable || m_tagRequest)
        return;

    m_tagRequest = true;
    m_tagNoteInFlight = 0;
    m_qown.fetchTags();
}

// The tree is kept before the links are asked for, since a link names its tag
// by the id the tree gave it.
void Session::onTagsReady(const QString &etag, bool writable, const QVector<NoteTag> &tags)
{
    m_cache.applyTags(tags, etag, writable);
    m_qown.fetchTagLinks();
}

void Session::onTagLinksReady(const QString &, const QVector<TagLink> &links)
{
    m_cache.applyTagLinks(links);
    settleOwedTags();
    m_tagRequest = false;
    emit tagsChanged();
    pushOwedTags();
}

// The links just read are the server's own account of the write before them,
// so what was owed on that note is owed no longer - unless the note was
// tagged again while they travelled, which is a change they know nothing of
// and which goes out next.
void Session::settleOwedTags()
{
    if (m_tagSettled == 0)
        return;

    if (m_cache.owedTags(m_tagSettled) == m_tagsSent)
        m_cache.clearOwedTags(m_tagSettled);

    m_tagSettled = 0;
}

// A note the server has never seen is left where it is: its tags are sent
// once the note has been created and the id it was tagged under has been
// carried over to the one the server chose.
void Session::pushOwedTags()
{
    if (!m_tagsAvailable || m_tagRequest)
        return;

    const QVector<qint64> owing = m_cache.notesOwingTags();
    for (int i = 0; i < owing.size(); ++i)
    {
        if (owing.at(i) <= 0)
            continue;

        m_tagRequest = true;
        m_tagNoteInFlight = owing.at(i);
        m_tagsSent = m_cache.owedTags(owing.at(i));
        m_qown.setNoteTags(owing.at(i), m_tagsSent, m_cache.tagEtag());
        return;
    }
}

// The tags are read again rather than guessed at: a path the server had never
// heard of has just been made into a tag with an id of its own, and the links
// of the note are the server's to say. What was owed stays where it is until
// those links arrive - it says exactly what the server has just been told,
// and letting go of it first would put the old tags back on the note for the
// length of a request.
void Session::onNoteTagsSet(qint64 noteId)
{
    m_tagSettled = noteId;
    m_tagRequest = false;
    m_tagNoteInFlight = 0;
    m_tagRetried = false;
    refreshTags();
}

// The database moved under the change, so what is owed stays owed and is
// offered again against the version that arrives. A second refusal is left
// for the next sync rather than answered with another read.
void Session::onNoteTagsStale(qint64 noteId)
{
    m_tagRequest = false;
    m_tagNoteInFlight = 0;
    if (m_tagRetried)
    {
        m_tagRetried = false;
        emit notice(tr("The tags changed on the server. The tags of %1 are waiting.")
                        .arg(m_cache.note(noteId).title));
        return;
    }

    m_tagRetried = true;
    refreshTags();
}

// A read that went wrong says nothing worth hearing: the notes sync reports
// the server's own troubles, and the tags are read again with the next pull.
// A change the user made is another matter, and keeps waiting.
void Session::onTagsFailed(const QString &error)
{
    const qint64 wrote = m_tagNoteInFlight;
    m_tagRequest = false;
    m_tagNoteInFlight = 0;
    if (wrote != 0)
        emit notice(error);
}

// Both the tags the server knows and the ones a note is waiting to be given,
// so a tag the user has just typed names a view of the notes at once.
QVariantList Session::tags() const
{
    const QHash<qint64, QStringList> carried = m_cache.noteTags();
    QMap<QString, int> counts;
    const QVector<NoteTag> known = m_cache.tags();
    for (int i = 0; i < known.size(); ++i)
        counts.insert(known.at(i).path, 0);

    QHash<qint64, QStringList>::const_iterator it = carried.constBegin();
    for (; it != carried.constEnd(); ++it)
    {
        const QStringList paths = it.value();
        for (int i = 0; i < paths.size(); ++i)
            counts.insert(paths.at(i), counts.value(paths.at(i)) + 1);
    }

    QVariantList rows;
    QMap<QString, int>::const_iterator row = counts.constBegin();
    for (; row != counts.constEnd(); ++row)
        rows.append(tagRow(row.key(), row.value()));

    return rows;
}

QVariantMap Session::noteTags() const
{
    const QHash<qint64, QStringList> carried = m_cache.noteTags();
    QVariantMap map;
    QHash<qint64, QStringList>::const_iterator it = carried.constBegin();
    for (; it != carried.constEnd(); ++it)
        map.insert(QString::number(it.key()), it.value());

    return map;
}

QStringList Session::tagsOfNote(int noteId) const
{
    return m_cache.tagsOf(noteId);
}

// Nothing is sent where nothing changed: an editor saved without the tags
// being touched hands back what it was given, and a write for that would
// spend one of the few tag changes the server takes in an hour.
void Session::setNoteTags(int noteId, const QStringList &paths)
{
    if (!m_tagsAvailable)
        return;

    const LocalNote note = m_cache.note(noteId);
    if (note.id == 0 || note.readOnly)
        return;

    const QStringList wanted = cleanTagPaths(paths);
    if (wanted == cleanTagPaths(m_cache.tagsOf(note.id)))
        return;

    if (!m_cache.tagsWritable())
    {
        emit notice(tr("The tags of the note folder are read-only on the server."));
        return;
    }

    if (!m_cache.setOwedTags(note.id, wanted))
    {
        reportUnwritable();
        return;
    }

    emit tagsChanged();
    pushOwedTags();
}

// The history of a note is read when its page is opened and held no longer:
// it is the server's record of the note, and one read an hour ago would
// offer to put back a version that has since been pruned.
void Session::loadVersions(int noteId)
{
    if (!m_versionsAvailable || noteId <= 0)
        return;

    // What was held is let go of here, so the page shows nothing of the note
    // before it while the answer travels.
    forgetVersions();
    m_versionsWanted = noteId;
    sendVersionRequest();
}

// One history is read at a time, a page opened while an answer is still
// travelling being served once that answer has been let go of.
void Session::sendVersionRequest()
{
    if (m_versionsBusy || m_versionsWanted <= 0)
        return;

    m_versionsAsked = m_versionsWanted;
    setVersionsBusy(true);
    m_qown.fetchVersions(m_versionsAsked);
}

QVariantList Session::noteVersions() const
{
    QVariantList rows;
    for (int i = 0; i < m_versions.size(); ++i)
        rows.append(versionRow(m_versions.at(i)));

    return rows;
}

// An answer about a note the user has left behind is dropped: the page that
// asked is gone, and the one now open is about another note, which is asked
// about in its place rather than left with an empty list.
void Session::onVersionsReady(qint64 noteId, const QVector<NoteVersion> &versions)
{
    setVersionsBusy(false);
    if (noteId != m_versionsWanted)
    {
        sendVersionRequest();
        return;
    }

    m_versions = versions;
    m_versionsNote = noteId;
    emit versionsChanged();
}

// Said rather than swallowed, as the trash's troubles are: the user asked
// the server for this and is waiting on the answer.
void Session::onVersionsFailed(const QString &error)
{
    setVersionsBusy(false);
    emit notice(error);
    if (m_versionsAsked != m_versionsWanted)
        sendVersionRequest();
}

void Session::forgetVersions()
{
    if (m_versions.isEmpty() && m_versionsNote == 0)
        return;

    m_versions.clear();
    m_versionsNote = 0;
    emit versionsChanged();
}

// A folder is asked about wherever the app is, tags or no tags: the tree is
// read from the files of the note folder rather than from its database. The
// request guards itself against a second one, so there is nothing to keep
// here about what is in flight.
void Session::refreshFolders()
{
    if (!m_qownNotes)
        return;

    m_qown.fetchSubfolders();
}

void Session::onFoldersReady(const QStringList &paths)
{
    m_cache.applyFolders(paths);
    emit foldersChanged();
}

QStringList Session::folders() const
{
    return m_cache.folders();
}

// The trash is read when it is opened rather than kept with the notes: it is
// a listing of the server's, and one read an hour ago would offer to put
// back a note somebody has emptied since.
void Session::loadTrash()
{
    if (!m_trashAvailable || m_trashBusy)
        return;

    setTrashBusy(true);
    m_qown.fetchTrash();
}

QVariantList Session::trashedNotes() const
{
    QVariantList rows;
    for (int i = 0; i < m_trash.size(); ++i)
        rows.append(trashedRow(m_trash.at(i)));

    return rows;
}

// Where the note was and when it was deleted are what the server names a
// deleted file by, the two of them together: a file deleted twice is in the
// trash twice, under the same original place.
void Session::restoreNote(const QString &originalLocation, double deleted)
{
    if (!m_trashAvailable || m_trashBusy || originalLocation.isEmpty())
        return;

    m_restoring.originalLocation = originalLocation;
    m_restoring.deleted = static_cast<qint64>(deleted);
    setTrashBusy(true);
    m_qown.restoreTrashed(m_restoring.originalLocation, m_restoring.deleted);
}

void Session::onTrashReady(const QVector<TrashedNote> &notes)
{
    m_trash = notes;
    setTrashBusy(false);
    emit trashChanged();
}

// The note is the folder's again, so it is pulled like any other: the server
// names it, and the list here is only told that its row has gone.
void Session::onTrashRestored(qint64)
{
    setTrashBusy(false);
    dropRestored();
    emit notice(tr("The note was put back."));
    if (m_busy)
        m_pullAfter = true;
    else
        fetchNotes();
}

void Session::dropRestored()
{
    if (m_restoring.originalLocation.isEmpty())
        return;

    for (int i = 0; i < m_trash.size(); ++i)
    {
        if (m_trash.at(i).originalLocation != m_restoring.originalLocation || m_trash.at(i).deleted != m_restoring.deleted)
        {
            continue;
        }

        m_trash.remove(i);
        break;
    }

    m_restoring = TrashedNote();
    emit trashChanged();
}

// Unlike a read of the notes, the trash is always opened by the user asking
// for it, so whatever went wrong with it is worth saying.
void Session::onTrashFailed(const QString &error)
{
    m_restoring = TrashedNote();
    setTrashBusy(false);
    emit notice(error);
}

// Only a note the server knows can be put back the way the server holds it,
// which is why a note it has never seen is turned away here as well as by
// its caller.
bool Session::abandonOwed(qint64 noteId)
{
    if (noteId <= 0)
        return false;

    QPair<LocalNote, LocalNote> asked;
    if (takeConflict(noteId, &asked))
        emit conflictsChanged();

    if (!m_cache.abandonOwed(noteId))
        return false;

    // The row is left holding the edit until the server's own version is
    // fetched over it, a pull being the only thing that carries one.
    m_pullAfter = true;
    reloadModels();
    return true;
}

void Session::discardLocal(int noteId)
{
    const LocalNote note = m_cache.note(noteId);
    if (note.id <= 0 || !(note.dirty || note.deleted))
        return;

    // A change the device would not let go of is still owed and still shown
    // on the note: the refusal is said rather than a refresh asked for that
    // would only bring the same change back.
    if (!abandonOwed(note.id))
    {
        reportUnwritable();
        return;
    }

    // With a run in flight the pull it was just promised carries the note
    // back; with nothing going out there is no drain to wait for.
    if (!m_busy)
        fetchNotes();
}

// The rest of the run is abandoned: whatever was owed stays owed, and is
// offered again the next time the notes are synced.
void Session::onApiFailed(const QString &error)
{
    const bool asked = m_announce;
    m_pending.clear();
    m_reconciling = false;
    m_pullAfter = false;
    m_announce = false;
    setBusy(false);
    reloadModels();
    if (m_syncTimer.isActive())
        m_syncTimer.start();

    if (asked)
        setError(error);
}

// Only the password is let go of: the notes and anything still owed stay where
// they are, so a fresh sign-in sends them rather than losing them. They stay
// bound to the account that made them, though, so a sign-in naming another
// account reads a cache of its own and never sees them. Being sent back to the
// sign-in page always needs a reason, so this one is never silent.
void Session::onUnauthorized(const QString &error)
{
    // Everything still travelling is let go of: an answer about this account
    // arriving after a different one has signed in would be taken for the
    // next account's. The cache is left alone, owed rows included.
    m_api.abandon();
    m_qown.abandon();
    m_syncTimer.stop();
    forgetServerState();
    m_config->setPassword(QString());
    setError(error);
}

bool Session::store(const LocalNote &note)
{
    // Nothing is offered to the server for a change the device did not keep:
    // the queue is read out of the cache, so there would be nothing to send.
    if (!m_cache.upsertLocal(note))
    {
        reportUnwritable();
        return false;
    }

    reloadModels();
    pushDirty();
    return true;
}

// A change the device refused is said rather than swallowed: the page would
// otherwise show what was never kept, and a note the editor saves is one the
// next sync could not send either. It is a notice rather than the error line
// for the reason a refusal is: it belongs to the edit rather than to a sync
// the user may not have asked for.
void Session::reportUnwritable()
{
    emit notice(tr("Couldn't save changes on this device. Storage may be full."));
}

QString Session::versionOfNote(int noteId) const
{
    return m_cache.note(noteId).etag;
}

int Session::saveNote(int noteId, const QString &title, const QString &content,
                      const QString &category, bool favorite, const QString &base)
{
    // Only an id of 0 asks for a new note. A note still waiting to be sent
    // carries a negative id, and editing it has to find that row rather than
    // start another one, or every save would leave a copy behind.
    LocalNote note = noteId != 0 ? m_cache.note(noteId) : LocalNote();
    if (note.readOnly)
        return note.id;

    if (note.id == 0)
        note.id = m_cache.nextTempId();

    note.content = content;
    note.title = chosenTitle(title, content);
    note.category = category;
    note.favorite = favorite;
    note.modified = QDateTime::currentDateTimeUtc().toTime_t();
    // The text was written from the version the editor opened, not from
    // whatever a pull has put in the cache since: the write is offered against
    // the one it was made from, so a note that moved while the dialog was open
    // is refused with the server's own version rather than written over. The
    // row is left carrying that version until the answer arrives, and a pull
    // before then leaves a dirty row alone. A row that has gone altogether
    // starts again as a note the server has never seen, and a version is
    // nothing for one of those to be offered against.
    const bool sameNoteStill = noteId > 0 && note.id == noteId;
    if (sameNoteStill && !base.isEmpty() && base != note.etag)
        note.etag = base;

    // 0 is no note at all, so it is the one answer for "this was not kept":
    // there is no id to go on with, and the refusal has already been said.
    if (!store(note))
        return 0;

    return note.id;
}

QString Session::sharedBody(const QString &text) const
{
    return SharedText::body(text);
}

QString Session::sharedLink(const QString &url, const QString &linkTitle) const
{
    return SharedText::linkBody(url, linkTitle);
}

void Session::setFavorite(int noteId, bool favorite)
{
    LocalNote note = m_cache.note(noteId);
    if (note.id == 0 || note.readOnly)
        return;

    note.favorite = favorite;
    store(note);
}

void Session::deleteNote(int noteId)
{
    const LocalNote note = m_cache.note(noteId);
    if (note.id == 0)
        return;

    // A note the server never saw can go at once - unless a create of it was
    // offered and never answered: the server may be holding it, and a copy
    // nobody here knows about would come back with the next pull. Such a row
    // waits, marked deleted, for the listing to say which note there is to
    // delete. A device that will not take the mark leaves the note where it
    // is rather than having it come back without a word.
    const bool mayBeThere = !note.createMark.isEmpty();
    const bool gone = isLocalOnly(note) && !mayBeThere
                          ? m_cache.remove(note.id)
                          : m_cache.markDeleted(note.id);
    if (!gone)
    {
        reportUnwritable();
        return;
    }

    reloadModels();
    pushDirty();
}

void Session::onLoginUrl(const QString &url)
{
    setBusy(false);
    m_loginUrl = url;
    emit loginUrlChanged();
    emit loginUrlReady(url);
}

void Session::onLoggedIn(const QString &server, const QString &user,
                         const QString &password)
{
    // The cache is bound before the credentials are applied: a sign-in may
    // name another account than the one whose password was refused, and
    // nothing of one may go out under the other. The account that leaves
    // keeps its own database, pending changes and all, for whenever it signs
    // in again.
    adoptAccount(server, user);
    m_config->setServerUrl(server);
    m_config->setUsername(user);
    m_config->setPassword(password);
    applyCredentials();
    // A fresh sign-in is worth a pull whatever the startup setting says.
    m_syncedOnStart = true;
    sync();
    emit loginSucceeded();
}

// The sign-in pages show the reason themselves, so it does not also become a
// notice over whatever the user is looking at.
void Session::onLoginFailed(const QString &error)
{
    setBusy(false);
    emit loginFailed(error);
}
