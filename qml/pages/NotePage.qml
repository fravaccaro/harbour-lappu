import "../components"
import "../notes/NoteFormat.js" as Format
import Opal.LinkHandler 1.0 as L
import QtQuick 2.0
import Sailfish.Silica 1.0

Page {
    id: page

    property int noteId
    property string title
    property string content
    property string category
    property bool favorite
    property bool readOnly
    // Carries an edit the server has not taken, which is the only state there
    // is anything to discard from.
    property bool dirty
    property int modified
    // The tags of the note, as paths. They are not part of the note, so they
    // are read beside it and only where the server carries them.
    property var tags: []
    // A Label cannot be selected and a TextEdit cannot draw the Markdown, so
    // the note is read as one or the other rather than as one control. The
    // header icon swaps between the rendered note and the text it reads as.
    property bool selectMode: false

    function load() {
        var note = app.notes.noteById(page.noteId);
        if (!note)
            return ;

        applyNote(note);
        page.tags = Lappu.tagsOfNote(page.noteId);
    }

    function applyNote(note) {
        page.title = note.title;
        page.content = note.content;
        page.category = note.category;
        page.favorite = note.favorite;
        page.readOnly = note.readOnly;
        page.dirty = note.dirty;
        page.modified = note.modified;
    }

    function headerDescription() {
        var cat = page.category === "" ? qsTr("Uncategorized") : app.notes.categoryLabel(page.category);
        return cat + " \u00b7 " + app.notes.relativeTime(page.modified);
    }

    function toggleTask(lineIndex) {
        app.notes.toggleTask(page.noteId, lineIndex);
        page.load();
    }

    function remove() {
        remorse.execute(qsTr("Deleting"), function() {
            app.notes.removeNote(page.noteId);
            pageStack.pop();
        });
    }

    // The page stays open: the note is not going anywhere, it is only going
    // back to the version the server holds, which the pull brings in.
    function discard() {
        remorse.execute(qsTr("Discarding"), function() {
            app.notes.discardLocal(page.noteId);
        });
    }

    // Named so a page pushed above it can come back to the note rather than
    // to whatever it was opened from, as the editor is named.
    objectName: "notePage"
    allowedOrientations: Orientation.All
    Component.onCompleted: page.load()
    onStatusChanged: {
        if (status === PageStatus.Active)
            page.load();

    }

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height + Theme.paddingLarge

        PullDownMenu {
            MenuItem {
                text: app.notes.pinnedNoteId === page.noteId ? qsTr("Unpin from cover") : qsTr("Pin to cover")
                onClicked: app.togglePin(page.noteId)
            }

            MenuItem {
                visible: !page.readOnly
                text: qsTr("Edit")
                onClicked: app.editNote(page.noteId)
            }

            // The rendered note is the reading view, and the selectable one is
            // the same note without its Markdown. Reading a passage out is the
            // one thing the pulley menu offers the body itself.
            MenuItem {
                visible: page.content !== "" || page.selectMode
                text: page.selectMode ? qsTr("Show formatting") : qsTr("Select text")
                onClicked: page.selectMode = !page.selectMode
            }

        }

        // The actions that change what the note is, rather than how it is
        // read, stand at the foot of the page. The destructive one is the
        // farthest from the thumb; the history, the one reached for most, is
        // nearest it.
        PushUpMenu {


            // A note the server has never seen has no history to read, and a
            // server keeping none is not asked for one.
            MenuItem {
                visible: Lappu.versionsAvailable && page.noteId > 0
                text: qsTr("Previous versions")
                onClicked: pageStack.push(Qt.resolvedUrl("NoteVersionsPage.qml"), {
                    "noteId": page.noteId
                })
            }


            MenuItem {
                visible: page.dirty
                text: qsTr("Discard waiting change")
                onClicked: page.discard()
            }
            
            MenuItem {
                text: qsTr("Delete")
                onClicked: page.remove()
            }

        }

        Column {
            id: column

            width: page.width
            spacing: Theme.paddingMedium

            PageHeader {
                id: noteHeader

                title: page.title
                description: page.headerDescription()
                // The star is a button of its own at the right edge, so the
                // title stops short of it while the category and time keep
                // the edge they always had.
                rightMargin: Theme.horizontalPageMargin + Theme.iconSizeSmall + Theme.paddingMedium
                descriptionRightMargin: Theme.horizontalPageMargin

                IconButton {
                    id: favoriteButton

                    width: Theme.iconSizeSmall
                    height: Theme.iconSizeSmall
                    icon.source: page.favorite
                                 ? "image://theme/icon-m-favorite-selected"
                                 : "image://theme/icon-m-favorite"
                    anchors {
                        right: parent.right
                        rightMargin: Theme.horizontalPageMargin
                        verticalCenter: noteHeader._titleItem.verticalCenter
                    }
                    onClicked: {
                        app.notes.toggleFavorite(page.noteId);
                        page.load();
                    }

                    Accessible.name: page.favorite ? qsTr("Remove from favorites") : qsTr("Add to favorites")
                    Accessible.role: Accessible.Button
                }

            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: page.readOnly
                wrapMode: Text.WordWrap
                color: Theme.secondaryColor
                font.pixelSize: Theme.fontSizeSmall
                text: qsTr("This note is read-only.")
            }

            // A change the server has not taken is said on the note itself and
            // not only in its menu. A note that looks ordinary while carrying
            // one is what made a refused edit feel like a fault here rather
            // than an answer from the server. Nothing is said while a run is
            // going out, or every ordinary save would show this on its way
            // through.
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: page.dirty && !app.notes.busy
                wrapMode: Text.WordWrap
                color: Theme.secondaryColor
                font.pixelSize: Theme.fontSizeSmall
                text: qsTr("A change to this note has not reached the server yet.")
            }

            TagChips {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: Lappu.tagsAvailable && page.tags.length > 0
                tags: page.tags
            }

            NoteBody {
                width: parent.width
                visible: page.content !== "" && !page.selectMode
                content: page.content
                readOnly: page.readOnly
                onTaskClicked: page.toggleTask(lineIndex)
                // A link in a note came from the server, so it is offered
                // rather than opened, the way every other link in the app is.
                // No title is passed: the markdown label is not carried by
                // onLinkActivated, and the note's own title would be a lie.
                onLinkActivated: L.LinkHandler.openOrCopyUrl(link)
            }

            // The rendered note is the reading view; this is the copyable one.
            // The Markdown is taken out, since a TextEdit can hold only plain
            // text, and a long press selects it for the system's copy menu.
            TextArea {
                id: selectArea

                width: parent.width
                visible: page.selectMode
                readOnly: true
                // A read-only field is not focused by a tap by default.
                focusOnClick: true
                // Reading is not writing: focusing the text must not bring up
                // the keyboard, and it must not scroll the page.
                softwareInputPanelEnabled: false
                autoScrollEnabled: false
                wrapMode: TextEdit.Wrap
                labelVisible: false
                backgroundStyle: TextEditor.NoBackground
                color: Theme.primaryColor
                font.pixelSize: Theme.fontSizeMedium
                text: Format.plainText(page.content)

                // A read-only Silica field does not take focus on a tap, and
                // its selection gesture starts only once the editor has focus.
                // Taking it as the field is shown is what lets the first long
                // press select rather than being spent asking for focus.
                onVisibleChanged: {
                    if (visible) {
                        forceActiveFocus();
                    } else {
                        deselect();
                    }
                }
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: page.content === ""
                color: Theme.secondaryColor
                font.pixelSize: Theme.fontSizeSmall
                text: qsTr("This note is empty.")
            }

        }

        VerticalScrollDecorator {
        }

    }

    RemorsePopup {
        id: remorse
    }

    // A note is read while the server is still being talked to, so a version
    // that arrives while the page is open is drawn where it stands: a pull
    // putting back what a refused edit was discarded from is the whole point
    // of discarding it, and waiting for the page to be left and opened again
    // would leave the note showing a change that is no longer there.
    Connections {
        target: Lappu
        onNotesChanged: page.load()
        // The tags arrive apart from the notes, a read of them following the
        // pull, so the note takes them when they do.
        onTagsChanged: page.tags = Lappu.tagsOfNote(page.noteId)
    }

}
