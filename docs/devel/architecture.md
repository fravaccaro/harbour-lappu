---
layout: default
title: Architecture
parent: Developers
nav_order: 1
---

# Architecture

## Source map

| Part | Purpose |
|---|---|
| `src/lappu/config.*` | Server URL, user name, TLS preference, the sort, view and sync settings and the pinned note, in `~/.config/org.frapps/harbour-lappu/settings.conf` |
| `src/lappu/secretsstore.*` | The app password in a device-lock collection of Sailfish Secrets |
| `src/lappu/loginflow.*` | Nextcloud login flow v2: ask for a login page, then poll until the server hands over an app password or twenty minutes pass |
| `src/lappu/httpclient.*` | `QNetworkAccessManager` wrapper: basic auth, custom methods, TLS preference |
| `src/lappu/notesapi.*` | Nextcloud Notes API v1 client, under the path the server serves that API at |
| `src/lappu/qownnotesapi.*` | QOwnNotes client: the request that says what the server carries, the folders of the note folder, its tags, its trash and the previous versions of a note |
| `src/lappu/notescache.*` | SQLite copy of the notes, of the tags and of the folder paths, in `notes.sqlite` |
| `src/lappu/notesmodel.*` | Holds the notes of the last pull, and hands them to QML as plain rows through `notes()` |
| `src/lappu/session.*` | QML-facing controller: login, sync, save, favourite, delete |
| `src/lappu/url.*` | Server URL normalisation |
| `src/lappu/sharedtext.*` | The note body a share makes, out of plain text or a link |
| `src/lappu/types.h` | Plain data structs (`LocalNote`, `NoteTag`, `TagLink`, `ServerApps`, `TrashedNote`, `NoteVersion`) |
| `qml/pages/*` | Silica UI |
| `qml/pages/ConflictPage.qml` | The two versions of a note that changed on both sides, and the three answers to it |
| `qml/pages/ViewsPage.qml` | The views the notes are narrowed by: all, favourites and uncategorized, the way into the trash, the categories as the folder tree they are, and under them the tags of the note folder with how many notes carry each |
| `qml/pages/TrashPage.qml` | The notes the server is holding in its trash, and the way to put one back |
| `qml/pages/NoteVersionsPage.qml` | The earlier versions the server is keeping of one note |
| `qml/pages/NoteVersionPage.qml` | One of those versions, drawn as the note read then, and the way to put it back |
| `qml/notes/NotesStore.qml` | The QML-side view of the synced notes: filtering, search, sort, category, tag and cover state |
| `qml/notes/NoteFormat.js` | Markdown helpers: excerpt, plain text, the subset of HTML a Silica `Label` draws, and how a slashed path is read, named, nested and sorted |
| `qml/components/*` | Shared QML: the notification wrapper, the support dialog, the Markdown bar and one stop of it, the nudge that tells a flickable it scrolls, the edit history, the note body, one item of a list, a Markdown table, a code block, one side of a conflict, the receiver for what other apps share, the tag chips and the field that frames them, and the three pieces both notes layouts share — the pulley menu, the header and a note's own menu |
| `qml/cover/*` | The cover page and its glyph |
| `qml/icons/*` | The icons the theme does not carry |
| `qml/modules/Opal/*` | Bundled Opal About, SupportMe and LinkHandler modules |

`src/main.cpp` publishes two context properties - `Lappu` (the session) and `Notes` - and the pages bind to those. It also adds `qml/modules` to the QML import path so the bundled Opal modules resolve at runtime. Networking stays in C++; QML holds no request and parses no server response.

## One writer

`Session` is the only thing that writes a note. `saveNote()`, `setFavorite()` and `deleteNote()` each write to `NotesCache` straight away, marking the row `dirty` - or `deleted` - and only then offer it to the server.

Every write to the note rows goes through `NotesCache::write()`, which answers whether the device took it. A disk with no room left and a `notes.sqlite` gone bad both refuse silently otherwise, and an edit believed kept but never written is one the next sync cannot send either. So `upsertLocal()`, `markDeleted()`, `abandonOwed()`, `setEtag()` and `remove()` answer as well, and `Session` acts on it: `store()` says so through `reportUnwritable()` and offers nothing to the server, there being nothing in the cache to send, and `saveNote()` answers `0` - the one id no note has - which is how `NoteEditPage` knows its text was not kept. The editor reads the answer in `onAccepted`, by which time the dialog has accepted and is being put away, so the text cannot be kept by refusing the close: `keepDraft()` hands it to the window, which opens another editor with it once the stack has settled, and the save is the user's to try again. A write that fails on the way back from the server - `settleWritten()`, `keepOwedOver()` - loses no note: the row stays under the id it had, still owed, and the next run offers it once more.

A note the server has named is **moved**, never deleted and written again. `markClean()` and `moveOwed()` - the settled and the still-owed halves of the same thing - both go through `NotesCache::replace()`: one transaction that carries the tags owed on the old id over, writes the row under the new one, and drops the old only once that has landed. A device that refuses then leaves the note under the id it had, still owed, where deleting first and inserting after would lose the edit between two rows. `applyRemote()` is one transaction for the same reason: a pull that cannot be written is rolled back whole, because notes dropped by the listing that landed and notes left stale by the writes that did not would be worse than a cache that stays as it was.

`NotesStore.qml` owns no notes of its own. It is filled through `ingest()` from `Notes.notes()` and hands every edit to `Lappu`, so the list is always a view of what the cache holds rather than a second copy that could drift from it.

`visibleNotes` is the one model a view binds to, and `syncRows()` **edits it in place**: rows are matched by `noteId`, moved and `set()` where they already exist, inserted where they do not, and the tail that is left over is removed. Clearing it and filling it again would be simpler and is what it used to do, but it destroys every delegate, and a delegate is where Silica keeps a remorse: `RemorseItem.execute()` parents itself inside the item it covers, and a destroyed countdown never runs its callback. Deleting one note redraws the list, so a clear-and-refill silently threw away the delete the user had started on a second note. Keeping the rows also keeps the view's place on every refresh.

## Sync rules

`Session::sync()` **sends what is owed before it pulls**, so a note edited on the phone is the one that stands rather than being overwritten by the older copy coming back. `pushNext()` drains `m_pending` one note at a time, choosing the verb from the row itself: a `deleted` row is a `DELETE`, a row whose id is not a server id yet is a `POST`, anything else is a `PUT`.

A run takes its queue when it starts, so a note written or deleted while one is going out is not in it. `pushDirty()` cannot start a second run against a busy session, so it sets `m_owedWhileBusy` and leaves; `flushOwed()`, at the end of `queueDrained()` and `onNotesReady()`, sends what was marked rather than leaving it for the next sync. Only an edit of the user's sets that flag, which is what keeps a note the server keeps refusing from earning a run of its own on every drain: such a row stays `dirty` and waits, exactly as before.

The answer to a write is taken against **the note that was sent**, held in `m_inFlight`, and not against the row as it stands now. `saveNote()` writes to the cache whatever is in flight, so a second tick landing while the first `PUT` is still travelling leaves the row holding an edit the server has not been told about. `settleWritten()` compares the row with `m_inFlight`: where they still agree it settles the row as before, and where they do not - a newer edit, or a delete made meanwhile - it calls `keepOwedOver()`, which adopts the server's id and ETag but leaves the row `dirty` so `flushOwed()` has something to send and the next write carries a version the server will accept. Settling blindly would both lose the newer edit and clear the mark that was to send it, which is the one way a note can be dropped without anything going wrong.

A `PUT` answered `404` means the server **no longer has the note**, which `noteIsGone()` reports on `deleted()` along with a `DELETE` that succeeded. `Session::onDeleted()` tells the two apart by the row: one marked `deleted` is a delete the user asked for and is simply removed, while one still `dirty` is a note that was taken away under an edit that was never offered to anybody. `restartOwed()` keeps that edit as a note the server has never seen - a fresh temporary id, no ETag, appended to `m_pending` so it goes out in the same run - carrying the title unchanged, since there is no second copy for it to be told apart from, and says so through `notice()`. The cover's pin follows onto the new id, and again onto the server's when `onCreated()` arrives.

A `PUT` is **conditional**. `NotesApi::updateNote()` sends the stored ETag as `If-Match`, wrapped in the double quotes the server compares against - the JSON `etag` attribute arrives bare, and a bare header would be refused by every write. An empty ETag sends no header at all, so a server too old to hand one out is written to unconditionally as before. A `POST` has nothing to match, and a `DELETE` is not checked server-side, so neither carries the header.

Which tag that is matters more than it looks. `NoteEditPage` reads a note once, when it opens, and can be held for as long as the user keeps it; a pull landing in the meantime writes the server's newer note into the cache row, and the newer ETag with it. `Session::saveNote()` reads the row again, so without help the older text would go out carrying the newer tag and land over a change nobody here had read - the one hole the conditional write exists to close. So the editor is told the version as it opens: `pushEditor()` passes `Lappu.versionOfNote()`, `NoteEditPage` carries it as `version`, and `NotesStore.saveNote()` hands it back as `base`. Where `base` is not the row's tag, `Session::saveNote()` writes the row back with the opening one, and the write earns the ordinary `412` and the ordinary conflict question, both texts to choose from. `NotesStore.saveNote()`'s `base` is optional: a tick from the list and a version put back from `NoteVersionPage` are made from the row as it stands and leave it out, which takes the cache's tag. A row that has gone altogether is a new note and is given no version for a write to be offered against.

A refused write answers `412` with the server's whole note as the body, which `NotesApi::reportConflict()` parses and reports on `conflicted()` rather than `failed()`: the server is healthy and nothing is lost, so `Session::onConflict()` ends in `pushNext()` like a success and leaves `m_pushed` alone. It settles the note by itself where it can - a row that is gone or already clean, a row marked `deleted` whose `DELETE` will go out unconditionally, or two sides that agree on title, content, category and favourite - and otherwise records the pair in `m_conflicts` and says so through `notice()`. `pushNext()` skips any id in that list, or every run would earn the same `412` again and add a second pair.

`m_conflicts` is held in memory alone. The local side of a pair is the `dirty` row in the cache, so an app closed before the user answers loses only the question, and the next run's `412` asks it again. The three resolvers each settle the original row: `resolveKeepMine()` adopts the server's ETag through `NotesCache::setEtag()` and leaves the row `dirty` for another conditional write, `resolveKeepTheirs()` calls `markClean()` with the server's note, and `resolveKeepBoth()` writes the local text to a fresh negative id through `m_cache.upsertLocal()` - never through `store()`, which would re-enter the push - and `markClean()`s the original with the server's note. A branch that left the original `dirty` with its stale ETag would fork another copy on every sync, so settling it is what the feature rests on. The cover keeps its pin on the original id: that is the note the user pinned, and the server's version is the one that goes on holding it.

A write refused by any other status takes a third route. `NotesApi::reportRefusal()` reports it on `refused()` rather than `failed()`, because a server that answers with a status of its own is plainly working: `Session::onRefused()` ends in `pushNext()`, so the refusal costs that one note its turn and not the whole queue. Nothing is thrown away either - the row stays `dirty` and is offered again by the next run. `401` is the exception and still leaves on `unauthorized()`, since it is about the account rather than the note and nothing else owed would fare any better.

`refused(int status, const QString &error)` carries the status because **naming the note is the caller's to do**. `NotesApi` knows neither which note was sent nor what it is called; `Session` holds it in `m_inFlight`, so `refusalNotice()` builds the wording there and `statusError()` keeps no `423` branch at all - a `GET` of the list is never answered with one, so the only caller left for that sentence is the session. `403` stays in `statusError()` as the fallback for a fetch.

The refusal is **always said**, though, and said through `notice()` rather than `errorMessage`: the edit was the user's own, so a tick that did not land is worth knowing about whether or not the sync was asked for, and the `if (error == m_error) return;` guard would otherwise hold back the second of two identical refusals - which is exactly what ticking a box on a locked note twice earns. A push the user did not ask for used to say nothing at all, which is how a note came to carry a change the server had refused without a word about it anywhere.

The status worth naming is **423**. The Notes app answers it for a locked file, through `\OCP\Lock\LockedException`, and only after `Util::retryIfLocked()` has tried five times itself; read-only is **403**, by way of `NoteNotWritableException`.

Two kinds of lock arrive as the same status. A transactional lock is the one Nextcloud takes for the length of a write, and it expires. A `ManuallyLockedException` from the `files_lock` app is one a user placed - the **Lock file** entry in the Files app - and it has no expiry at all: it stands until somebody unlocks the file, and until then no client can write to it. The message therefore says the note is *locked* rather than in use, because that is the word that leads the user to the Files app, and adds that the change is waiting, which is the part that needs nothing further from them.

A message is read once, so the notes being held shut are gathered as well as announced. `heldShut()` picks out the two statuses that hold a note rather than going wrong the once - `423` and `403` - and `rememberLocked()` puts the id of the note in flight into `m_locked` against the status it earned, behind `lockedCount` and `lockedNotes()`. The id rather than the note, so the rows handed to QML are read out of the cache and no name goes stale.

`m_locked` is kept in memory alone, for the reason `m_conflicts` is: the row is still `dirty`, so the next run earns the same refusal and makes the list again. Emptying it is one rule rather than a removal at each of the places a note stops being held - `pruneLocked()`, called from `reloadModels()`, drops every entry whose row owes the server nothing, which covers the write that landed, the change discarded and the note deleted alike. `logout()` clears it by hand, since it empties the cache without going through a reload. `LockedNotesPage` lists them with the reason for each and says where a lock is lifted, and a row in `NotesListHeader` is the only way in: as with conflicts, a page arriving over the user's work during a refresh would be an ambush.

One word, one meaning: `NotesModel` hands QML the note's own permission as `readOnly`, named as `LocalNote::readOnly` is, while `lockedCount` counts notes whose *change* the server would not take. The first is a property of the note, the second of what is owed on it.

The row keeps waiting rather than being retried harder or given up on. There is nothing the app can do about a lock from this side, and **a file nobody can write is also a file nobody can change**: the only version an owed row keeps `applyRemote()` from fetching is the one the edit was made from, so waiting costs the user nothing and dropping the edit would cost them the work. The server names the holder in its log:

```
ManuallyLockedException "files/Notes/Home/Weekly meal plan.md" is locked,
existing lock on file: files_lock/f989125b-...
```

`Session::discardLocal()` is the way out for a user who would rather have the note back than go on waiting - a change made offline, one thought better of, or one a lock is holding indefinitely. `abandonOwed()` drops any question recorded for the note, calls `NotesCache::abandonOwed()` to clear `dirty` and `deleted` without settling the row against any version, and sets `m_pullAfter`; `discardLocal()` then pulls itself when nothing is in flight, there being no drain to wait for. It refuses a note the server has never seen - there is no version to fall back on, so letting go of the edit would be letting go of the note - and a row that owes nothing, there being nothing to discard.

The pages offer it as **Discard waiting change**, shown only where `dirty` reaches QML through `NotesModel`, and `NotePage` carries a line of its own saying a change has not reached the server. That line is what keeps waiting from reading as breakage: it is hidden while `busy`, or every ordinary save would flash it on the way through. Without it the note looked untouched while holding a change the server had refused, which is what sent the user to the conflict page for an answer.

A pull is the other place an owed row is reconsidered. `applyRemote()` asks `stillOwed()` rather than reading `dirty` straight: a row whose title, content, category and favourite already match what the server sent is a write that **landed and whose answer never arrived** - the watchdog cut the reply off, or the network dropped between the server writing and the client hearing - and taking the server's note settles it. Left owed it would be offered again against an ETag that has since moved on and earn a `412` the user would have to answer for no reason. A `deleted` row is never settled this way: the note still being listed is the whole of what is owed.

Two paths lead into the push, and they differ in how loudly they fail:

* `sync()` sets `m_announce` and `m_pullAfter`, so it reports a server it could not reach and pulls afterwards.
* `pushDirty()`, which runs whenever credentials are applied, clears both. An owed note is offered as soon as it is made, but a flush the user did not ask for stays quiet and leaves the note waiting.

`queueDrained()` decides whether to pull: either the run asked for one, or something was actually pushed and **Refresh after saving a note** is on, or a write was refused as out of date, which is proof the server holds something newer. A push that sent nothing cannot otherwise trigger a pull, which is what stops a note the server keeps refusing from driving an endless loop; the conflict clause is the one exception, and it stays bounded at one pull per run because a pull carries no ETag and so cannot itself be refused.

## Automatic refresh

`applySyncTimer()` holds a `QTimer` that only ticks while the app runs; nothing in Sailfish OS wakes Lappu for a refresh. The timer is restarted at the end of `onNotesReady()` and `onApiFailed()`, so the interval is measured from the last run rather than from when it was set.

The startup refresh is behind `syncIfStartupWanted()` and its `m_syncedOnStart` latch, because `applyCredentials()` runs again whenever credentials are re-applied and would otherwise pull more than once. A fresh sign-in is the exception: `onLoggedIn()` sets the latch and syncs regardless of the setting, since a new account has nothing to show until it does.

## What the server carries

A server with the QOwnNotes app installed can do more than one without it, and the features that need it are shown only where they would work. `Lappu.qownNotes` is the one boolean that says so, false until a probe says otherwise.

`QownNotesApi::probe()` is that probe, and it is a single `GET /ocs/v1.php/cloud/capabilities`: the app publishes itself under `ocs.data.capabilities.qownnotes`, so nothing has to be guessed at from a path. Only the current app counts. The older `qownnotesapi` app publishes no capability and is **not supported**, so a server carrying nothing but that one is answered for as if it carried neither.

Every other answer leaves the flag false - no such key, a status that is not `200`, a server that cannot be reached. A missing app is the ordinary case and is worth no message: the sync of the notes themselves says whatever is to be said about the server. `401` is the exception and goes to `Session::onUnauthorized()` like any other, because it is the account that was refused rather than the app, and a password the server has stopped taking has to send the user back to signing in even on a launch that syncs nothing.

The probe leaves `m_busy` alone, so a capabilities request that stalls cannot leave `sync()` returning at its own guard. It goes out from `applyCredentials()`, which is where the server, the user and the app password are all known, and `probe()` ignores a call made while one is already on its way - signing in applies the credentials twice in a row. The answer is kept in memory alone and never written to `settings.conf`: it is a fact about this server rather than a setting of the user's, so it is asked again on the next launch. `logout()` puts it back to false and calls `forget()` first, since a probe still travelling would otherwise answer about the account just left.

## Where the notes are asked for

The answer also says **where the notes themselves live**. The QOwnNotes app serves the same Notes API v1 under the path it publishes as `api_base`, normally `/index.php/apps/qownnotes/api/v1/`, so `onProbed()` hands that path to `NotesApi::setNotesRoot()` and everything about the sync carries on unchanged: the same verbs, the same JSON, the same `If-Match` and the same `412`. Without the app the root is the Notes app's own, `/index.php/apps/notes/api/v1/`, which is what `setNotesRoot()` falls back to when it is given nothing. A capability that names no usable path - one that is not a plain absolute path, or that carries `..` or a host of its own - is still a server carrying the app, so `apiBaseOf()` answers with the documented path rather than taking the app for missing.

Because the root is the probe's to say, **nothing is sent until the probe answers**. `sync()` and `pushDirty()` write down what was wanted in `m_syncWhenProbed` and `m_owedWhileProbing` and return, and `flushProbeWaiters()` runs it once `onProbed()` has set the root. A sync carries what is owed with it, so one that was waiting answers for a push that was waiting too. The wait is bounded by the same watchdog every other request has: a capabilities request that stops moving is cut off after thirty seconds and reported as the app being absent, which leaves the Notes app path and lets the sync go.

Neither waiter sets `m_busy`, which is why a probe cannot leave the app looking busy for good. `logout()` clears them both along with the root, since a sync held back on behalf of an account that has been signed out of is one that must not go out afterwards.

`forget()` disowns a probe rather than stopping it - nothing in the app aborts a reply but the watchdog - so a request it let go of is still travelling when the next sign-in starts one of its own. `takeReply()` counts the requests that have not been answered and takes only the last of them, or the old server's answer would decide where the new server's notes are asked for. It is the same rule `m_inFlight` keeps for a write: an answer is taken against what was sent, not against whatever is current when it lands.

The probe hands all of that over as one `ServerApps`: whether the app is there, the base it serves its APIs under, and whether the tags, the trash and the versions can be used. The folders need no flag of their own - a server carrying the app has them to list. One struct rather than several arguments is what keeps a capability added later from touching the signal, `onProbed()` and every connection in between.

## Tags

Tags are the QOwnNotes app's, not the Notes API's: the app keeps them in `notes.sqlite`, the note folder database its desktop and Android clients share, and serves them as QOwnNotes API 1.1 under the same `api_base`. They are therefore a **second sync surface** rather than a field of a note, and everything about them is drawn and asked for behind `Lappu.tagsAvailable` alone - the capability `qownnotes.tags.available`, which is false wherever the app is missing or the server cannot open that database. A server without them is a server Lappu says nothing about tags on: no pulley item, no chips, no request.

`QownNotesApi` sends them on an `HttpClient` of its own, so a tag request and the capabilities probe cannot be taken for one another's answer, and a tag read that stalls is cut off by the same watchdog without touching `m_busy`. Three requests are used: `GET tags` for the tree, `GET tag-links` for what carries what, and `PUT note/{id}/tags` with `{"tagPaths": [...]}` to set the tags of one note. The paths are what travels, never ids, because `PUT` creates a path the server has never seen - so a tag is made by naming it. `POST`, `PATCH` and `DELETE tags` are not used: there is no screen here for renaming, moving, recolouring or deleting a tag, and `tags/batch` belongs to a multi-select this app does not have.

The tree arrives nested and is flattened onto one path per tag by `collectTags()`, since nothing here nests one: a tag is a filter, and a path tells two apart. `linksOf()` drops a link the server could not place on a note and a `stale` one, both of which name a file this device knows nothing about.

`NotesCache` keeps them in the same database as the notes, in four tables: `tags` and `note_tags`, which are the server's and are **replaced whole** by each read, `tag_state`, which holds the `notes.sqlite` ETag and whether that file may be written, and `owed_tags`, which is the device's own - the tags the user set on one note, as a line per path, kept until the server takes them. `noteTags()` lays the links out by note and lets an owed row override them, so a tag just typed names a view of the notes before any request has gone out. The ETag goes back out as `If-Match`, bare: these endpoints hand it out bare and compare it as given, unlike the Notes app, which compares one wrapped in the quotes of an HTTP tag.

Tags are not in `LocalNote` and not in `sameNote()`, so a tag change never marks a note `dirty` and never rides the note queue. `Session` runs them as a short chain of its own: `refreshTags()` reads the tree, `onTagsReady()` keeps it and asks for the links - a link names its tag by the id the tree gave it - and `onTagLinksReady()` keeps those, says `tagsChanged()` and calls `pushOwedTags()`. One tag request is in flight at a time, guarded by `m_tagRequest`; the chain is started by `onProbed()` and by `onNotesReady()`, so the tags follow every pull.

`setNoteTags()` writes what the user chose to `owed_tags` and offers it after, so a note tagged with no server in reach keeps its tags and sends them later. It sends nothing where nothing changed - an editor saved without the tags being touched hands back what it was given, and the tag endpoints are among the few the server rate-limits - and turns a change away with a notice where `GET tags` said the database may only be read. A note the server has never seen is passed over by `pushOwedTags()`: its tags are owed under the temporary id, and `markClean()` carries them onto the id the server chose through `moveOwedTags()`, which is also why `remove()` forgets the tags of a note that is gone.

A write is answered three ways. `noteTagsSet()` reads the tags again rather than guessing: a path the server had never heard of has just become a tag with an id, and the links are the server's to say. What was owed is **not** let go of there but in `settleOwedTags()`, once the links that confirm it have arrived - it already says exactly what the server has been told, and clearing it first would put the note's old tags back for the length of a request, so a tag just added would be seen to vanish and return. The row is kept where the user tagged the note again while the answer travelled, since the links know nothing of that change and `pushOwedTags()` sends it next. `noteTagsStale()` is the `412` of a database that moved under the change; what is owed stays owed, the tags are read again, and the change goes out against the version that arrives - once, after which it waits for the next sync rather than chasing a file that is moving faster than the app can answer. Anything else reaches `tagsFailed()`, which is said through `notice()` only where a write was in flight: a read that went wrong is the notes sync's business to report.

`logout()` drops the tables with the flag, a tag belonging to the note folder of the account being left.

## Subfolders

A note's category *is* its subfolder path, and the Notes API can only name a folder that has a note in it. `GET subfolders` is the one request that can name an empty one, so it is asked for behind `Lappu.qownNotes` alone - subfolders are read from the files of the note folder, needing neither `notes.sqlite` nor a second Nextcloud app, which is what sets them apart from the tags and the trash.

The answer is the root node of a tree; `collectFolders()` flattens its `children` depth-first onto one path per folder and drops the root, which names the note folder itself and is no category. **Only the path is taken.** The node also carries `noteCount` and `noteCountRecursive`, but the counts stay local, worked out from `allNotes` as they always were: two sources for one number would disagree the moment a note is moved with no server in reach, and a folder with no note is simply a count of zero. The request guards itself with `m_folderRequest` and travels on a fourth `HttpClient`, so a folder read and a tag read cannot be taken for one another's answer.

A read that fails says nothing at all - there is no `foldersFailed()`. Nothing the user asked for waits on it, the categories of the notes being drawn either way, and the notes sync reports the server's own troubles. `401` is the one exception, since being sent back to sign in needs a reason.

`NotesCache` keeps the paths in a `folders` table, replaced whole by each read and dropped by `logout()`. They are kept rather than held in memory the way the trash is: an empty folder is a view the user chose, and it should still be there after a restart with no server in reach. `Session::refreshFolders()` runs from `onProbed()` and `onNotesReady()`, beside `refreshTags()`, and `onFoldersReady()` writes them and says `foldersChanged()`.

On the QML side `NotesStore.serverFolders` holds the paths, taken by `ingestFolders()`. `namedCategories()` is now the union of three things: the categories the notes name, the **ancestors** of those - `Work/Projects` means `Work` exists on disk too - and the server's folders. Ancestors are filled in whether or not the app is there, since an indented child with no parent above it reads as a mistake. The rows gain `depth`, and `NoteFormat.comparePaths()` sorts them step by step rather than as whole strings, or `Work-notes` would come between `Work` and `Work/Projects`, the hyphen sorting below the separator. `FilterItem` takes the `depth` as an indent and is now what `ViewsPage` draws its categories with - the page had grown a hand-written copy of that row - and `CategoryPickerPage` draws the same tree. The filter itself is untouched: `filterCategory` is the whole path and is matched exactly, so a folder shows the notes directly in it.

## The trash

The trash is the QOwnNotes app's too, and needs Nextcloud's own Deleted files app under it: the capability `qownnotes.trash_app` says whether both are there, and `Lappu.trashAvailable` is the only thing the Trash entry and its page are drawn behind. Two requests are used - `GET trash` for the listing and `POST trash/restore` to put one back - on a third `HttpClient`, for the reason the tags have one of their own: the user may open the trash while the tags are being read, and neither answer may be taken for the other's.

A deleted note is named by **where it was and when it went**, the pair, since a file deleted twice is in the trash twice under the same original place. `TrashedNote` carries that pair with the title and the folder, and nothing else: `GET trash?content=0` is asked with the text left out, because no screen here shows it and asking for it would have the server open every file in the trash. An entry naming no original location is dropped by `trashedNotesOf()` - it is one nothing could be done with. The restore sends `X-QOwnNotes-Relink-Tags: 1`, so a note comes back carrying the tags it went in with rather than bare; the `id` it answers with may be null, which means the note was restored somewhere the folder does not list, and is still a note out of the trash.

`Session` holds the listing in memory alone, as it holds the conflicts: it is a listing of the server's rather than anything of this device's, and one read an hour ago would offer to put back a note somebody has emptied since. So `loadTrash()` is called by the page opening and by its **Refresh**, `trashBusy` is the page's own indicator and leaves `m_busy` to the notes, and `setTrashAvailable(false)` - on a server without a trash and on `logout()` - drops the listing with the flag. A restore takes the row out of the list itself through `dropRestored()` and then pulls, or sets `m_pullAfter` where a run is in flight, so the note comes home through the ordinary sync rather than being invented here. Unlike a read of the notes, anything that goes wrong with the trash is always said: the user asked for it, so a `503` from a server whose Deleted files app is off is an answer rather than noise.

`TrashPage` is a plain list of `Lappu.trashedNotes()`, taken again on `trashChanged()`. A row does not open the note - there is nothing to open it into until it is a note of the folder again - so tapping one opens its menu, where **Restore** is. The Trash entry itself is a `FilterItem` with `countVisible` false, since the trash is only read once it is opened and a count would have to be a guess.

On the QML side `NotesStore` holds `noteTags`, the map the filter reads, and a `tags` model of `{path, count}` rows, both taken from the session by `ingestTags()` on `tagsChanged()`. `filterKind` gains `"tag"` beside `"category"`, with `filterTag` holding the path, and `setFilter()` clears whichever of the two the chosen view does not use. The tags are listed in the footer of `ViewsPage` rather than on a page of their own: both are ways of narrowing the notes, and a tag is chosen exactly as a category is. The chips are three components ported from Askare - `TagChip`, `TagChips` and `TagEditor`, framed by `IconField` - which know nothing of notes: they take paths and hand them back. A per-note read goes to `Lappu.tagsOfNote()` rather than through the store's map, which is there so that filtering a long list does not cost a query per note.

## Previous versions

A version is Nextcloud's own: the Versions app keeps one of every file it holds, so the QOwnNotes app only has to hand them over. `qownnotes.versions_app` says whether both are there, and `Lappu.versionsAvailable` is the only thing the pulley item and its two pages are drawn behind. One request answers for the whole history - `GET note/{id}/versions` returns every version **with its text**, so reading one asks the server nothing more - on a fifth `HttpClient`, for the reason the tags and the trash have one each.

Two of the three fields the server sends are left alone. `humanReadableTimestamp` is worded in the server's locale, where `NotesStore.relativeTime()` is already translated into the phone's, and `diffHtml` marks its changes with `<del>` and `<ins>`, which are outside the subset of rich text a Silica `Label` draws - and a diff is not what was asked for here anyway: a version is shown as the note read then. So `versionsOf()` keeps the `timestamp` and the `data`, and drops an entry with no usable time, which is half of what names a version.

`versionsReady()` carries the note id, so an answer about a note the user has already left is dropped rather than drawn over another note's history. A failure is **always** said through `notice()`, as the trash's failures are: the user opened the page and is waiting on it. `503` is the one worth naming - it is how the app answers where the Versions app is off, which is a server that keeps no history rather than one that went wrong.

`Session` holds the list in memory alone, as it holds the trash and the conflicts: it is the server's record of the note, and one read an hour ago would offer to put back a version Nextcloud has pruned since. `loadVersions()` runs when the page opens and on its **Refresh**, clearing what it held first so the page shows nothing of the note before it, and `versionsBusy` is the page's own indicator and leaves `m_busy` to the notes.

There is **no restore endpoint**, and none is wanted. `NoteVersionPage` puts a version back by handing its text to `NotesStore.saveNote()` with the note's own title, category and star, so it is an ordinary edit: it goes through the one writer, is sent and conflicts like any other, and the text it replaced becomes a version of its own. Nothing but the writer renames a note, so an old version's text never brings an old name with it. The page is drawn with `ConflictVersion`, the component the two sides of a conflict already use, and comes back to the note itself rather than to the list, found by the `notePage` object name as a share finds the editor.

## The title is the note's name

A note's title is its **file name**, held apart from the content, which carries the whole document. The Notes **v1** API does not work the title out from the content the way the deprecated v0.2 one did: a write that carries no title has the server fall back to "New note", so the client owns the name. `bodyFor()` sends it with every `POST` and `PUT`; the server sanitises it (it is a file name, and a duplicate gains a sequential number) and hands the result back, which the cache adopts through `markClean()`, so the name a page shows before the first pull is confirmed or corrected by it.

`bodyFor()` also sends the `modified` stamp. The server bumps the file's own time on a content change but not on a title- or category-only edit, so leaving it out would have such an edit keep its old time and drop back down a list sorted by it, moments after the local save had lifted it to the top. `Session::saveNote()` stamps the edit with the current time and the server adopts what it is given; `setFavorite()` leaves the stored time be, since favourites float to the top of their own accord.

The name is the writer's. `NoteEditPage` gives it a field of its own above the body, and `chosenTitle()` in `session.cpp` saves what was typed verbatim, so **nothing renames a note but the writer** - a name set on the server or in Files outlives an edit made on the phone. `noteTitle()` survives only as the fallback for an empty field, naming the note after the first line of its content and taking off the markers that open a heading or a list item, as the server's own clients do, so a note jotted down in a hurry is still called something.

Everything else that writes a note hands the stored name back untouched. `NotesStore.toggleTask()` passes `note.title` along with the flipped content, because a save is the only way to tick a box and a derived title would quietly rename the note; `setFavorite()` and `deleteNote()` reuse the stored row and never touch it.

Because the content is the whole document, its first line is ordinary text and is drawn like any other, including a first line that repeats the title: `previewBlocks()` on the note page, `excerpt()` in the rows and cards, and `plainText()` on the cover all begin at the top, so every row carries its true `lineIndex` and a task flips the right box. The name shown above the body - by `NotePage` and the cover - is the file's, kept apart from the text, so a note that opens by repeating its name simply shows that line both places.

A note that has not reached the server borrows a **negative id** until the server names it. That id is what the cover may be holding, so `onCreated()` remaps it: if `coverNoteId` is the local id being replaced, it is rewritten to the id the server gave. Without that, pinning a brand-new note would leave the cover blank after its first sync.

Such an id is an ordinary id everywhere else, and treating it as a stand-in for "no note" is a mistake worth guarding against. Only `0` means no note: `saveNote()` starts a new note for `0` alone, so that editing an unsent one finds its row instead of forging another, and the cover counts any non-zero id as a pin.

## Messages to the user

A passing message has one route: `app.showToast()` in `qml/harbour-lappu.qml` hands it to the single `LappuNotification`, which publishes a transient notice. Anything the session reports through `errorMessage` arrives that way, as does a note that is no longer there. No page carries its own copy of `errorMessage`.

Something the user is owed but that is not an error travels on `notice()`, a plain signal, instead. `errorMessage` is a property, and its `if (error == m_error) return;` guard would hold back the second of two identical notices; it also reads as a failure, which a refused write is not. Like `unauthorized`, a notice is said whether or not the sync was asked for, because a change the user can see needs a reason.

A failed sign-in is the exception: `loginFailed` reaches the sign-in pages, which say so in place, because the reason belongs to the form the user is looking at. That is why `onLoginFailed()` in `session.cpp` does not also set `errorMessage`. A sign-in that simply runs out of time takes the same route: `LoginFlow::onDeadline()` cancels the poll and fails with a reason.

## Drawing a note

`NoteFormat.previewBlocks()` turns the content into the rows `NoteBody` draws. Most rows are one line, but a table and a fenced code block are each a single row standing for every line they were written on, so **a row is not a line** and each one carries the `lineIndex` it began at. `taskClicked` reports that number rather than the row, because `NotesStore.flipLine()` indexes the content by line and a row number would tick the wrong box under any block.

`blockAt()` asks about a fence before a table. Inside a fence nothing is Markdown: a row of pipes is code, a hash is a hash, and `MarkdownCode` draws the lines as `Text.PlainText`, which is both why nothing needs escaping there and why nothing can be read by mistake. The panel takes a `ScrollHint` like the grid and the Markdown bar, since a line too wide to show is the one thing a block that does not wrap has to admit to. An unclosed fence takes the rest of the note, as it does everywhere else.

Inside a line the same rule holds one level down. `richText()` splits the backquoted spans out first and marks up only what lies between them, so the asterisks of a snippet are not read as emphasis:

```js
var parts = String(t).split(/(`[^`]+`)/)
```

A line is then known by what it begins with, and the order of those questions matters: a task before a bullet, since a task is also a bullet, and a quote before either, since a quote may hold one. What marks a task is the brackets rather than the bullet — `-`, `*` and `+` all open a list item, which is what the server's own renderer accepts, and `1.` and `7)` open an ordered one — and `NotesStore.flipTaskLine()` replaces only the brackets, so the bullet a note was written with survives a tick.

A heading row carries its `level`, a nested row its `indent`, and a list row its `marker`; none arrives pre-marked, because size, weight and offset belong to the drawing. A list row is one of three kinds — `bullet`, `ordered` and `task` — and `MarkdownListItem` draws it: the marker set against the right edge of a column as wide as a two-digit number, and the text hanging beside it, so a line long enough to wrap lines up under itself and the items of a numbered list stand in a line. A number is drawn as it was written and never renumbered, since a note may count its items from anything. `gapBefore` is the room the row asked for above it — `small` between the items of one list, `medium` around a list as a whole and around a heading, nothing at the very top of the note or directly under a blank line or the rule over the footnotes — and `NoteBody.gapOf()` is what turns that name into `Theme` units, as `headingSize()` turns a level into a size.

What makes a table a table is the row of dashes directly beneath its header, with one cell per column. That test is the whole of it, and it is deliberately strict: a sentence carrying a stray `|` has to keep reading as a sentence. A cell may hold inline Markdown, and `lineToHtml()` escapes it first, since a note may have angle brackets of its own; a cell keeps its links whole, unlike a task line, whose row is itself the tap target.

The row carries the Markdown of the block rather than a model of cells, and `MarkdownTable` parses it again where it is drawn. Nothing between the two has to agree on a shape, and the component can be handed any block at all: it draws nothing for one that is not a table.

Columns are measured, which QML offers no declarative way to do. `MarkdownTable.remeasure()` runs on a change of content or width and assigns `columnWidths`; the measuring is done in the header's **bold** so a column cannot clip the name above it, by a hidden `Label` rather than a `TextMetrics`, which keeps the ruler in the very font the cells are drawn in. No column is allowed past the width of the note, so one long cell wraps instead of pushing the rest out of reach, and the grid flicks sideways when the columns together want more room than the page has. A grid that scrolls does not say so while it sits still, so it is nudged once when it is built, by the same `ScrollHint` the Markdown bar uses - started after `remeasure()`, since until the columns have widths there is no telling whether anything is hidden, and capped at what is actually hidden, so a table the note has room for does not move. `NoteBody` puts the grid behind a `Loader`, unlike its other rows, since a note of a hundred lines should not build a hundred of them.

### Footnotes

A footnote is the one mark whose meaning is not local: `[^1]` says nothing without the `[^1]: ...` line that answers it, and that line may be written anywhere in the note. So `previewBlocks()` reads the note twice before it draws anything. `footnotesOf()` collects the definitions, stepping over a fence whole - inside one a definition is code like any other line - and `footnoteOrder()` hands out the numbers by walking the body and taking each defined reference the first time it is met.

The number, not the label, is what the reader sees. A note referring to `[^1]`, `[^bignote]` and `[^comment-1]` in that order draws 1, 2 and 3, which is how Nextcloud Text and Obsidian both behave and what keeps a hand-numbered note from reading out of order. A reference the note never defines points at nothing and is left exactly as it was written; a definition the body never refers to is still shown, numbered after the rest. The comment threads Nextcloud writes as `[^comment-1]` are footnotes like any other here: Lappu has no comment UI to give them, and the syntax is already readable as a footnote.

The numbering travels as a parameter rather than as state, so `lineToHtml()`, `richText()` and `markedUp()` all take an `order` and a caller with none leaves references alone. That is what `MarkdownTable` does, which is correct twice over: a footnote may not appear inside a table, and the cells are parsed again in a second pass that knows nothing of the note around them.

Definitions are skipped **in place** rather than cut out of the text. `pushRow()` counts the lines a definition took and draws nothing for them, so every row after it still carries the line it was written on and a task still flips the right box. The notes themselves are appended by `footnoteRows()` as `kind: "footnote"` rows ordered by number, opened by a `kind: "rule"` row that `NoteBody` draws as a Silica `Separator`. The parting is a line rather than a gap because a note with blank lines of its own would not show one. All of these stand for no line of the note, so they carry `-1`.

A reference is drawn as `<sup><a href="footnote:id">`, which makes it a link Qt will offer like any other. `NoteBody.followLink()` swallows anything addressed `footnote:` instead of re-emitting it, because the target is inside the note: nothing is opened and `Opal.LinkHandler` never sees it. An id is matched as `[^\]\s&<>"]+`, excluding the characters escaping would rewrite, so the label read in a definition is the same label read in the body.

List excerpts and the cover have no room for any of this, so `stripMarkdown()` takes the markers out: `stripBlocks()` for what marks a whole line - the dashes of a table, a fence, a `>`, a bullet, a task's brackets, the label opening a footnote - and `stripSpans()` for what marks a run of text inside one. A table row gives up its pipes only when the line is fenced by them, which again leaves prose alone. A footnote reference goes entirely rather than becoming its number: there is no list under an excerpt for a number to point at, while what the footnote says is kept, since it is still part of the note.

An excerpt is the note as written: `excerpt()` strips the markup from the whole content, so a note whose first line repeats its name shows that line here too. The cover reads the same way through `plainText()`.

## Shares from other apps

The desktop file declares one share method, `note`, with both `text/plain` and `text/x-url` as capabilities, so the sharing list names Lappu once. `ShareReceiver.qml` holds the receiving end. It knows nothing of notes: it reports what arrived through `textShared` and `linkShared`, which is what lets it be dropped into a test harness, and `qml/harbour-lappu.qml` makes a note body of it through `Lappu.sharedBody()` or `Lappu.sharedLink()`.

Both plain text and links are read off the bus through a `DBusAdaptor` on `/share/note` (`org.sailfishos.share`). There is no `ShareProvider` for that method: one would claim the same path, so a share arriving while the app was already open would never reach the adaptor, and the browser's links arrive as `status` and `linkTitle` rather than the `name` and `data` a `ShareResource` is specified with ([sailfish-components-webview#180](https://github.com/sailfishos/sailfish-components-webview/issues/180)), which a provider would discard before any handler ran. The system's own mail and messages apps take the same D-Bus route for links, and a `ShareAction` is kept beside the adaptor only to read a configuration into resources.

`ShareAction.resources` is a plain `QVariantList`, so each resource is a map holding the keys the system's own share pages read - `type`, which is a mime type here rather than the `ShareResource` enum, beside `status` and `linkTitle`. The type is therefore what says whether a share is a link or a passage, and is believed over anything else: a passage shared from the browser arrives as `text/plain` with its text in `status` and no `data`, so guessing from the fields alone would take it for an address and throw it away as one no note could follow. Only a share naming no type at all is guessed at.

The bus name - `org.frapps.harbour-lappu`, the organisation and application names of the desktop file joined by a dot - is claimed in `main.cpp` after the window has loaded, which is what the Share documentation asks for: claiming it from QML races with the objects the receiver puts on the bus. `ExecDBus` in the desktop file is what starts the app for a share when it is not already running.

`SharedText` shapes the body and nothing else writes: text keeps its lines, with `\r\n` and `\r` made into `\n`; a link becomes `[name](address)` when it was named, and the bare address otherwise, since the renderer's link ends at the first `)` or `]`. An address no tap could have followed gives an empty string, which the window reports as nothing worth writing down - the app reads no directory of the device, so a `file:` path is turned away rather than written into a note that could not open it.

A share is never saved by itself. `openSharedNote()` holds it in `pendingShare` and `writeShare()` pushes `NoteEditPage` with the body in it, so the share is an edit waiting to be accepted like any other. The wait matters twice over: on a cold start the window is still on `StartPage` and the navigation that follows would throw a dialog away, and a share arriving before anyone has signed in has nowhere to go until `configuredChanged` says otherwise. `writeShare()` therefore pushes only when the stack is idle **and** the current page is not the start or sign-in pages (`shareBlocked()`), leaving `pendingShare` set until then; `showMain()` is what retries after it has pointed the stack at the notes, and `pendingAgain` covers a replace that is still busy. Clearing the body only at the push is what stops a wipe from dropping the only copy.

`openNewNote()` takes the same path for a cover tap during a cold start: `pendingNewNote` waits behind `ready` and `shareBlocked()`, and `flushPending()` runs both waiters after `showMain()`. Without an account the flag is simply cleared - the cover has always been quiet until someone has signed in. One thing it does that a share must not: an editor already on the stack, found by its `noteEditPage` object name, is left where it is and raised by `activate()`, since a second empty editor would only bury the note being written. A share pushes its own even so, because skipping the push would drop the body it carries.

## Links

No link is handed to the browser by the app. `Opal.LinkHandler` shows it first, which matters most for the links inside a note, since those came from the server rather than from the app. `NoteBody` only re-emits `linkActivated`, so the page that holds it decides, and both the page and the component's own example call `LinkHandler.openOrCopyUrl()`.

## Sandbox layout

Sailjail gives the app three private directories, named after the `OrganizationName` and `ApplicationName` of the desktop file:

* `~/.config/org.frapps/harbour-lappu` - `settings.conf`
* `~/.local/share/org.frapps/harbour-lappu` - `notes.sqlite`
* `~/.cache/org.frapps/harbour-lappu` - whatever the web view leaves behind; nothing the app writes itself

The permissions are `Internet`, `Secrets` and `WebView`; no document or picture directory is asked for, and receiving a share needs none - sharing is open to every app, and a Harbour package is refused for asking for it by name. The config and share directories are declared for the system backup through `X-HarbourBackup`.
