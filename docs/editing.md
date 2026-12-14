---
layout: default
title: Writing a note
parent: Using Lappu
nav_order: 3
---

# Writing a note

**New note** in the pulley menu of the notes list opens an empty note; **Edit**, in the menu of a note or on the note itself, opens one that already exists. Either way the page is a dialog: the change is kept when you accept it with **Add** or **Save**, and dropped when you navigate back.

Above the text sit the star of the note, beside its title, the category below it, and the tags below that where the server carries them, so none of them needs a second visit.

While the keyboard is open the page gives the writing what room it can: the name of the page, the star, the category and the tags fold away as the keyboard rises, and come back when it is closed. **Add** or **Save** stays where it is throughout.

## A note from another app

Text and links can be sent to Lappu from wherever they already are: a page or a selection in the browser, a message, anything that offers **Share**. Lappu stands in that list as **New note**, and choosing it opens the very dialog the pulley menu opens, with what was shared already in the body.

Sharing saves nothing by itself. The note is written when you accept with **Add**, exactly as one typed by hand is, so the text can be edited, named or given a category first - and navigating back keeps none of it.

A page shared with its name arrives as a Markdown link, `[the name](the address)`, so the note reads as the name while the address is still there to tap. A page shared without one, and any address shared on its own, is written as the address alone. Only an address a tap could have followed is taken - `http`, `https` and `mailto` - and a share holding nothing else is turned away with *There was nothing in that to write down.*

The Title field is left empty, so unless you fill it in the note is named after its first line, as any other note written here is.

Sharing before signing in loses nothing either: Lappu says *Sign in, and what you shared opens as a new note*, and the dialog opens as soon as the account is in place.

## The title is the note's name

The **Title** field at the top of the page is the name of the note, which on the server is the name of its file. It is not part of the text: the body below holds the whole document, and the two are kept apart exactly as Nextcloud keeps them.

Changing the title **renames the note**. Nothing else does - editing the body, ticking a task or favouriting a note all leave the name alone - so a note you renamed in Nextcloud, or in the Files app, keeps that name when you edit it here.

Leave the title empty and the note is named after the first line of the body instead, with a leading `#` or list marker taken off the way Nextcloud does. That way a note jotted down in a hurry still has a name, and it is listed under it straight away rather than waiting for the next refresh to learn what the server called it.

The body is shown in full, so a first line that repeats the title appears under it as well: the title is the file's name, kept apart from the text, and nothing in the body is hidden to avoid saying it twice.

## The Markdown bar

The bar above the text opens with undo and redo, and the rest of it applies Markdown to the selection, or, with nothing selected, inserts the markers and leaves the cursor between them. The buttons stand on one line, and when they want more room than the screen has the bar can be dragged sideways; the rest of the page stays where it is. It slides and comes back once as the page opens to say so, and stops the moment you drag it yourself. A screen wide enough for every button sees no such nudge.

| Button | Writes |
|---|---|
| **B** | `**bold**` |
| *I* | `*italic*` |
| U | `<u>underline</u>` |
| S | `~~strikethrough~~` |
| List | `- ` at the start of the line |
| Task | `- [ ] ` at the start of the line |
| Link | `[label]()`, with the cursor left in the brackets |
| H1 - H6 | `#` to `######` at the start of the line |
| ▦ | an empty two-column table |
| ¹ | a footnote: `[^1]` here, and `[^1]: ` at the foot of the note |

A heading button **replaces** whatever heading the line already had rather than adding more hashes, so tapping H2 on an H1 line makes it an H2.

A tap on the bar leaves the keyboard up, so several marks can be added one after another without it closing between them, and so does dragging the bar to reach a button further along it. A drag that starts on a button scrolls the bar rather than writing anything.

The table button is the one that writes more than markers. It lays down a header row, the row of dashes under it and one empty row, always on lines of its own, and leaves the first column name selected so typing renames it:

```
| Column | Column |
| --- | --- |
|  |  |
```

Add a row by writing another line of the same shape, and a column by adding a cell to every row, the dashes included. Writing `:---`, `---:` or `:---:` in the row of dashes puts that column's text left, right or centre.

The footnote button writes in two places at once, which no other button does: a reference where the cursor is, and the note it refers to at the foot of the text, with the cursor left after the colon ready for what it says. It numbers the reference with the lowest number the note has not used, so inserting one twice gives `[^1]` and `[^2]`.

## Footnotes

A footnote lets an aside sit out of the way of the sentence that needs it. Write a reference where the aside belongs, and the note itself on a line of its own:

```
The meeting is on Tuesday.[^1]

[^1]: Moved from Monday.
```

The reference can be named anything without spaces - `[^1]`, `[^bignote]`, `[^why]` - and the note can be written anywhere, not only at the end. Lines indented under a note belong to it.

Reading the note, a reference is drawn as a small raised **number** and the notes are gathered together under the body, below a line that separates them from it, whatever order they were written in. The numbers are counted in the order the references appear, so a note that refers to `[^5]` before `[^2]` still reads 1 then 2, and you never have to renumber anything by hand. A reference the note never defines is left as you typed it, since there is nothing to point at.

Tapping a raised number does nothing: it points inside the note you are already reading.

Nextcloud writes its comment threads using the same syntax, with names like `[^comment-1]`. Lappu has no separate comment view, so these are shown as ordinary footnotes - the text is all there, under the body with the rest.

## Undo and redo

The two arrows at the head of the Markdown bar undo (↩) and redo (↪). They stand before the formatting buttons, divided from them by a rule, and at the end of the bar that keeps its place against the margin - so they are reached without dragging the bar, however little of it the screen shows. An arrow is dimmed when there is nothing in that direction.

Typing is gathered into steps rather than recorded letter by letter, so one undo takes back the last run of typing. Each tap on the Markdown bar is sealed as its own step, so formatting can be taken back without losing what was written before it.

## Reading a note

The name of the note stands at the top of the page with a star beside it: filled when the note is a favourite, outlined when it is not. Tapping the star changes that, as it does in the editor. The tags the note carries are drawn as chips under it, on a server that has them.

The note page draws the Markdown rather than showing the markers: emphasis and strikethrough as written, bullets as bullets, and a link as a link.

A **heading** is set in its own size as well as in bold, so `#` is larger than `##`, and `###` and below read as bold at the size of the text around them. It is given a little room above and below it, except at the very top of the note, where there is nothing above it to be set apart from.

A **list** is set in from the margin, with its bullet or number in the gutter and the text beside it, so an item that runs onto a second line lines up under the text rather than under the marker. A numbered list is drawn with the numbers it was written with - `1.` or `1)` - and is not counted again here. A list is given room above and below it as a whole, and its items sit close together; a list of tasks is no different, so a checklist reads as one thing rather than as a row of separated lines.

A **quote** - a line opening with `>` - is set in the dimmer text colour with a bar down its left side instead of the `>`. Consecutive quoted lines share one unbroken bar, and a quote written `>>` is indented a step further.

**Code** is left exactly as it was typed. A span between backquotes, `` `like this` ``, is set in a fixed-pitch font, and nothing inside it is read as Markdown, so asterisks in a snippet stay asterisks. A block fenced by ``` lines is drawn on a faint panel in the same font, with its lines unwrapped: where a line of code ends is part of what it says, so a line wider than the screen is reached by dragging the panel sideways rather than by folding it. The panel slides and comes back once as the note opens to say there is more of it, and stops the moment you drag it yourself; a block whose longest line fits does not move.

A **nested** list item or task is indented the way it was written, two spaces to a step: its marker and the text beside it move in together.

Tapping a link does not hand it straight to the browser. Because a note may have been written anywhere and synced in, the link is shown to you first, with the address in full and the choice to open it, copy it or share it.

A **task line** is drawn with a checkbox, and tapping the row ticks or unticks it there and then, without opening the editor. The whole row is the tap target, so a link inside a task line keeps its label but is not followed. What marks a task is the brackets, not the bullet in front of them: `- [ ] something`, `* [ ] something` and `+ [ ] something` are all tasks, and ticking one writes back the bullet it was written with. The same three characters all start a plain bullet.

A **table** is drawn as a grid with its header in bold, not as the pipes it was written with. What makes a table a table is the row of dashes directly under the header, which is why a sentence with a stray `|` in it is left as the sentence it is. Each column is as wide as its widest cell, and when the columns together want more room than the screen has, the grid can be dragged sideways; the rest of the note stays where it is. It slides and comes back once as the note opens to say so, the way the Markdown bar does, and stops the moment you drag it yourself. A table the note has room for sees no such nudge. A link in a cell is a link, and is offered the same way as any other.

In the notes list and on the cover, where there is no room for any of this, the markers are simply taken out: a table reads as its cells, a quote as its text, and a code block without its fences. A footnote reference goes with them, since there is no list of notes under an excerpt for a number to point at, while what the footnote says is kept with the rest of the text.

A note the server marks read-only says so and cannot be edited. An empty note says that too, rather than showing a blank page.

A tick is a change like any other and goes to the server straight away. If the server will not take it - a locked file is the usual reason - you are told why, and the tick waits on the phone until the next refresh can send it; see [Sync, files and permissions](files).

## Previous versions

Where the server keeps a history of the notes - the QOwnNotes app with Nextcloud's own Versions app under it - the note's push-up menu carries **Previous versions**. It lists the earlier versions Nextcloud is holding of that note, newest first, each named by how long ago the server took it with the date under it and the opening of what it said. The note as it stands now is not among them: it is the note you just came from.

Tapping one opens it as a note rather than as a list of changes - the Markdown drawn the way the note page draws it, so you read the note as it stood then. Its tasks are not tappable and its links are offered rather than followed, as a link anywhere else is.

**Restore this version** writes that text back over the note. It is an ordinary edit: it goes to the server like anything else written here, the name, the category and the star are left as they are, and the text it replaced becomes a version of its own, so nothing is lost by putting an old one back.

The list is read from the server each time the page opens, and the pulley's **Refresh** asks again. Nothing of it is kept on the phone, so a history cannot be read with no server in reach.

## Categories and favourites

**Category** opens a picker holding the folders of the note folder, drawn as the tree they are, with room to type a new one. A note created from inside a category starts in that category.

A category is a folder, so a nested one is written with slashes - `Work/Meetings` - and typing a name that has never been used puts the note in a folder of that name. In the picker a nested folder is listed under the one it lies in and named by its own last part; on a server with the QOwnNotes app, folders holding no note yet are offered there too. The whole path is what the picker's field holds and what the note itself is labelled with.

**Tags** stand below the category on a server that carries them - see [Notes and views](notes) for what makes a server one. The tags the note already has are drawn as chips, each with a cross that takes it off; the tags the note folder holds and this note does not carry are offered as outlined chips below them, and a tap adds one. **New tag** makes a tag the folder has never had: type its name, or a name with slashes in it to nest it under another, as `Work/Projects` does.

Tags are not part of the note, so they are not written to the note's file: they go to the tag database the QOwnNotes apps share, and only when you accept the dialog. A tag set with no server in reach waits on the phone like any other change and is sent by the next refresh.

The **star** at the end of the Title field marks the note a favourite, the same star the notes list draws beside the name. It folds away with the keyboard, and the title takes the room it stood in. Tapping it fills it in or empties it, and like everything else on the page it is only written when you accept the dialog; the star beside the note's name and the long-press menu of a note in the list offer the same thing without opening the editor.

## Deleting

**Delete** is offered in the menu of a note and in the note's push-up menu. It asks for a moment first, so a mistaken tap can be called back before the note goes. Deleting the note that is pinned to the cover gives the cover back to the notes list.

**Discard waiting change** stands beside it while a note is carrying a change the server has not taken yet, and gives the note back the version the server holds. The note itself says when it is carrying one. See [Sync, files and permissions](files).
