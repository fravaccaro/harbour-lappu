#ifndef LAPPU_NOTESAPI_H
#define LAPPU_NOTESAPI_H

#include <QObject>
#include <QString>
#include <QVector>

#include "httpclient.h"
#include "types.h"

class NotesApi : public QObject
{
    Q_OBJECT

public:
    // One request is in flight at a time, so the answer is read as whatever
    // was last asked for.
    enum Operation {
        Idle,
        FetchList,
        Create,
        Update,
        Delete
    };

    explicit NotesApi(QObject *parent = nullptr);

    // The sentence a password the server will not take earns. It is said from
    // here wherever it is met, the account rather than the notes being what
    // was refused: every client of the same server meets the same answer.
    static QString passwordRefusedError();
    // Where the Notes app serves this API, which is where the notes are asked
    // for unless the server says they live somewhere else.
    static QString notesAppRoot();

    void setServer(const QString &serverUrl);
    void setCredentials(const QString &user, const QString &password);
    void setIgnoreSslErrors(bool ignore);
    // The path this API is served under, which is the Notes app's own until a
    // server that carries the QOwnNotes app names the one it publishes. Both
    // serve the same API, so nothing but the prefix differs. An empty root
    // puts the Notes app back.
    void setNotesRoot(const QString &root);

    // Asks for every note, content included, as the Notes API hands them out
    // in a single answer.
    void fetchNotes();
    void createNote(const LocalNote &note);
    void updateNote(const LocalNote &note);
    void deleteNote(qint64 id);
    // Whatever was asked for is no longer wanted. The request is let go of
    // and the operation forgotten, so an answer that would have been read as
    // the next one's cannot arrive: the account it was asked for has left.
    void abandon();

signals:
    void notesReady(const QVector<LocalNote> &notes);
    // Carries the id the note was kept under here, so the caller can let go
    // of the one it made up.
    void created(qint64 localId, const LocalNote &note);
    void updated(const LocalNote &note);
    void deleted(qint64 id);
    void failed(const QString &error);
    // A password the server will not take again. It travels apart from failed()
    // because it asks the session to stop rather than to retry.
    void unauthorized(const QString &error);
    // The note as the server holds it, from the answer to a write it refused
    // because the version written over was not the one it had. It travels
    // apart from failed() because nothing is wrong with the server and nothing
    // is lost: the edit is only unsettled until it is said which side to keep.
    void conflicted(const LocalNote &remote);
    // A write the server answered with a status of its own. It travels apart
    // from failed() because the server is plainly well: whatever else is owed
    // can still be offered, and the note stays owed for the next run. The
    // status goes with it because what a refusal means for the note is the
    // caller's to say: it knows which note was sent, and this does not.
    void refused(int status, const QString &error);

private:
    void onFinished(int status, const QByteArray &body);
    void onFailed(const QString &error);
    void send(const QByteArray &method, const QString &path, const QByteArray &body,
              const QString &etag = QString());
    void handleWrite(Operation operation, int status, const QByteArray &body);
    void reportWritten(Operation operation, const QByteArray &body);
    void reportConflict(const QByteArray &body);
    void reportRefusal(int status);
    void reportStatus(int status);
    QString notesPath() const;
    QString notePath(qint64 id) const;

    HttpClient m_http;
    QString m_server;
    // Carries its trailing slash, so a path is made by appending to it.
    QString m_notesRoot;
    Operation m_operation;
    qint64 m_pendingId;
};

#endif
