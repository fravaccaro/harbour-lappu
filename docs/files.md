---
layout: default
title: Sync, files and permissions
parent: Using Lappu
nav_order: 4
---

# Sync, files and permissions

## When the notes are refreshed

**Refresh** in the pulley menu is always there, and the settings page offers three ways to have it happen by itself:

* **Refresh when the app starts** - one refresh when Lappu opens, and no more
* **Refresh after saving a note** - fetches the server's changes once a saved note has been sent
* **Automatic refresh** - every 5, 15, 30 or 60 minutes, or off

Automatic refresh runs **only while Lappu is running**. Sailfish OS wakes nothing on the app's behalf for this, so a phone with Lappu closed is not refreshed until it is opened again. The interval is counted from the end of the last refresh rather than from when it was chosen, so a refresh you ask for yourself also pushes the next one back.

Signing in refreshes whatever the startup setting says, because a new account has nothing to show until it does.

## Which app the notes come from

The notes are kept by one of two Nextcloud apps, and Lappu asks the server which it has rather than being told. A server with the **QOwnNotes** app installed has its notes read and written there; any other server uses the **Notes** app, which is the ordinary case. Nothing about refreshing, saving or sharing changes either way, and there is no setting for it: the first thing Lappu asks a server after signing in is what it carries, and the first refresh follows the answer.

A server with that app is also asked for its **folders**. The Notes app knows a folder only by the notes in it, so an empty one cannot be mentioned at all; the QOwnNotes app lists them, and Lappu adds them to the views and to the category picker. Nothing is created, renamed or deleted from here - a folder is made by putting a note in it, as before.

The same answer says whether the server keeps a **trash** for the notes, which takes Nextcloud's Deleted files app as well as the QOwnNotes one. Where it does, the deleted notes can be listed and put back from the views page; where it does not, nothing of the sort is shown or asked for. Nothing is deleted on the server any differently for it: the trash is Nextcloud's, and a note Lappu deletes goes into it like a file deleted anywhere else.

It says too whether the server keeps a **history** of the notes, which needs Nextcloud's own Versions app under the QOwnNotes one. Where it does, the note's push-up menu offers [its previous versions](editing#previous-versions); where it does not, nothing of the sort is shown or asked for. The history is the server's own, kept by Nextcloud for every file it holds, so Lappu neither makes versions nor prunes them - putting an old one back is simply an edit.

The same answer says whether the server has **tags**. They are kept in a database of the note folder rather than in the notes, so they travel on their own: a refresh reads them after the notes, and a tag set here is sent to that database and not written into the note's file. A tag that could not be sent waits on the phone like any other change. Where the server has no tags, Lappu neither shows them nor asks for them.

## What a refresh does

A refresh **sends what is owed before it fetches anything**. Saving a note, favouriting it or deleting it writes the change to the copy on the phone straight away and marks that note as owed; the refresh offers the owed notes to the server first, then pulls the server's notes over the result.

Doing it in that order is half of what keeps a note edited on the phone from being overwritten by the older copy coming back from the server. The other half is the check below: an edit carries the version of the note it was made from, so a note that changed on the server as well is not quietly written over but handed back to you to settle.

## Editing with no server in reach

A change made with the server out of reach stays marked as owed. It survives closing the app and is offered again by the next refresh, so nothing has to be retyped.

A note created while the answer could not get home is handled the same way, with one extra step: the next refresh asks the server what it holds before offering the note again. If the note was made after all, the copy on the server becomes the note and nothing is created twice; if it was not, the note goes out then. The copies a network can make of one create are named in a message, and the extras can be deleted.

A note created offline is listed and can be opened and edited like any other; it is only waiting for the server to give it an id. Lappu does not announce a server it could not reach unless you asked for the refresh yourself, so working offline is quiet rather than a stream of complaints.

A network that accepts the connection but never answers - a café or hotel Wi-Fi waiting for you to agree to its terms is the usual culprit - is given about half a minute of silence before the refresh is abandoned and said to have failed. A slow answer is not cut off: the wait only runs out while nothing at all is arriving.

## When the phone cannot keep a note

The notes live in a file on the phone, and a phone with no room left - or a file that cannot be written any more - is the one thing that can stand between an edit and being kept. Lappu says so rather than pretending: *Couldn't save changes on this device. Storage may be full.*

A tick or a favourite that could not be kept goes back to what it was, and nothing is sent to the server that the phone did not keep. A note the editor could not keep is not lost with the dialog either: it opens again with the text still in it, so **Save** can be tried once there is room. Nothing already written is touched by the write that failed, and the note keeps the version it had.

## When the server will not take a note

A refusal that names one note costs that note its turn and nothing more: the rest of what is owed still goes out in the same refresh, and the refused note stays owed for the next one. **Nothing you wrote is ever thrown away by a refusal**, whatever its reason. You are told the moment it happens, rather than only on some later refresh - the change was yours, and a box that did not stay ticked is worth a word.

**A note is locked on the server** is the one worth recognising, and the message names it: *Shopping list is locked on the server*. Nextcloud lets a file be locked on purpose - the **Lock file** entry in the Files app - and a lock placed that way does not expire. While it stands, nothing can write to that note: not Lappu, not the web page, not the desktop client. The change waits on the phone and goes out by itself on the first refresh after the file is unlocked in Nextcloud, so there is nothing to redo here. The same message can also mean the server was briefly busy writing the file, which passes on its own, so it is worth one more refresh before going looking for a padlock.

Waiting costs you nothing while the lock stands: a file nobody can write is also a file nobody can change, so the note on the phone is not hiding some newer version of itself. The note says so plainly while it waits - *A change to this note has not reached the server yet* - so a change that has not landed is never left looking like a note that simply went wrong.

**The note is read-only on the server** is a different thing, and it is about permission rather than a lock: a note shared with you to read, or one whose folder you cannot write to. Lappu will not let you edit a note it already knows is read-only.

## Which notes are locked

A message is gone the moment it has been read, so the notes being held shut are also gathered in one place. A row at the top of the notes counts them - *2 notes locked on the server* - and opens a page that names each one and says whether it is locked or read-only. The page explains where to lift a lock, pulls down to refresh so the retry is where you are when you lift it, and offers **Discard waiting change** on any note you would rather have back than go on waiting for. Tapping a note opens it.

The list is made by the refusals a refresh earns, not kept on the phone, so it is empty when Lappu starts and fills again with the first refresh. A note leaves it the moment its change lands.

## Letting a waiting change go

A change can also be given up on, which is the thing to reach for when a lock is not going to lift, or when the change was a mistake. **Discard waiting change** stands in the menu of a note and in the note's push-up menu for as long as the note has something waiting; the change is let go of and the note is refreshed back to the version the server holds. It is offered only for notes the server already knows: one written on the phone and never yet sent has no version to go back to, so discarding it would simply be deleting it, which **Delete** already does.

## When the note itself is gone

A note can be deleted elsewhere - on the web page, or on another device - while a change to it is still waiting here. The note is gone and there is nothing left to write to, but the change was yours and nobody has seen it, so it is kept as a new note of the same name and sent as one. Lappu says so when it happens: *… was deleted on the server. The change made here is kept as a new note.* If the deletion was the point and the note is not wanted back, deleting it again is all it takes.

## When the same note changed twice

An edit sent to the server carries the **version of the note it was made from**, and the server refuses it if that is not the version it holds - which is exactly the case where someone else, or another device, changed the same note in the meantime. Nothing is lost by the refusal: the note stops being offered, the refresh carries on with everything else, and the notes page grows a row at the top counting the notes that are waiting to be settled. The row takes its place without moving the page under you: the title stays in view when you are at the top, and a list you are reading further down stays where it was.

A note you have open in the editor is no different: the version is the one it had when you opened it, so a refresh that brings a newer note while the dialog is up does not lend your older text the newer version. Accepting the dialog then asks the same question as any other refusal, with both texts to choose from, rather than writing over what the server has since been given.

Tapping that row opens the two versions, the phone's above the server's, with three answers in the pulley menu:

* **Keep my version** - the edit is sent again, this time over the version the server just showed, so it lands rather than being refused a second time
* **Keep the server's version** - the server's text takes the note, and the edit made on the phone is let go of
* **Keep both** - the server's version takes the note back, and the text written on the phone goes on as a **note of its own**

Where both sides happened to end on the same name, text, category and star there is nothing to ask, so the note is settled without a word.

A note **deleted** on the phone is deleted on the server whatever became of it there: a delete is never refused over a version.

The questions themselves are not kept anywhere. Closing Lappu before answering one loses it, and the conflict page is empty until the next refresh - which finds the same note again, because the edit is still waiting on the phone.

A server too old to tell Lappu which version of a note it holds is written to the way it always was: last write wins, with nothing to refuse and nothing to ask.

Refreshing before a long edit, and again afterwards, is still the way to be asked as little as possible.

## Where the copy is kept

Sailjail gives Lappu three private directories of its own, named after the organisation and application in the desktop file:

| Path | Holds |
|---|---|
| `~/.config/org.frapps/harbour-lappu` | `settings.conf` - the server address, the user name, the sort, view and sync settings, the pinned note |
| `~/.local/share/org.frapps/harbour-lappu` | `notes-<account>.sqlite` - the copy of the notes, one file per account |
| `~/.cache/org.frapps/harbour-lappu` | whatever the web view leaves behind while signing in; nothing the app writes itself |

The app password is not in any of these. It is kept in Sailfish Secrets, in a collection locked with the device lock.

The config and data directories are declared for the system backup, so a backup made by Sailfish OS carries the settings and the local copies of the notes. Signing out deletes the file of the account being left and leaves any other account's file where it is.

## Permissions

Lappu asks for three:

* **Internet** - to reach your server; there is nothing to show without it
* **Secrets** - to keep the app password in the device-lock storage rather than in a plain file
* **WebView** - to show the sign-in page of the server inside the app, so your own password is never typed into Lappu

No document, picture or other directory of the device is asked for. Receiving text and links shared from other apps asks for nothing further: every app may be shared with, and Lappu takes no files, only what another app hands it directly.
