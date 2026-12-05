/*!
    \qmltype NotesListHeader
    \brief The header of the notes view: its name, anything left unsettled, and the search field.

    Stands above the notes whichever way they are laid out, so the list and the
    grid share one of these rather than a copy each. It holds no model: the
    caller passes \c title, \c conflictCount, \c lockedCount and \c searchText
    and answers the signals, and gives \c flickable the view it heads.

    Two rows sit under the title, each shown only while its count is above
    zero: \c conflictCount for the notes that changed on both sides, and
    \c lockedCount for the ones the server is holding shut. The search field
    follows \c searchVisible, and the field looks after its own
    focus: showing it is a request to type in it, and hiding it calls the
    search off, which empties the field and so reports an empty \c searchRequested.
    \c searchText is what the field starts from when the header is built with
    the search already open, which is the case when the layout itself is rebuilt.

    Because those rows and the field come and go, the header is not the same
    height at every moment. \c flickable is what keeps that from moving the
    view under the user: at the top of the view the header stays on the
    beginning, so a row appearing does not carry the title out of sight, and
    further down the notes being read stay where they are.

    \qml
    NotesListHeader {
        width: parent.width
        flickable: listView
        title: notes.listTitle
        conflictCount: Lappu.conflictCount
        lockedCount: Lappu.lockedCount
        searchVisible: page.searchVisible
        searchText: notes.searchText
        onConflictClicked: pageStack.push(Qt.resolvedUrl("ConflictPage.qml"))
        onLockedClicked: pageStack.push(Qt.resolvedUrl("LockedNotesPage.qml"))
        onSearchRequested: notes.searchText = text
    }
    \endqml
*/
import QtQuick 2.0
import Sailfish.Silica 1.0

Column {
    id: root

    property string title
    property int conflictCount: 0
    property int lockedCount: 0
    property bool searchVisible: false
    property string searchText: ""
    property Flickable flickable
    // The height the view's contentY is measured against, kept from before the
    // header last changed so the beginning can still be recognised after it.
    property real _heightBeforeChange: 0

    signal conflictClicked()
    signal lockedClicked()
    signal searchRequested(string text)

    function applySearchVisible() {
        if (root.searchVisible) {
            if (searchField.text !== root.searchText)
                searchField.text = root.searchText;

            searchField.forceActiveFocus();
            return ;
        }
        searchField.text = "";
        searchField.focus = false;
    }

    // A view keeps its contentY when its header resizes, which at the
    // beginning would leave the title scrolled away under a row that has just
    // arrived: the view is still where it was, but the beginning has moved
    // down by the row. The view is held on the beginning when it was there,
    // and moved after the notes when it was not, so neither jumps.
    function holdView() {
        // originY is 0 until the view has placed its header, and nothing below
        // it has been measured to move then.
        if (!root.flickable || root._heightBeforeChange <= 0 || root.flickable.originY === 0)
            return ;

        var change = root.height - root._heightBeforeChange;
        if (root.flickable.contentY <= 1 - root._heightBeforeChange)
            root.flickable.contentY -= change;
        else
            root.flickable.contentY += change;
    }

    onSearchVisibleChanged: root.applySearchVisible()
    onHeightChanged: {
        root.holdView();
        root._heightBeforeChange = root.height;
    }
    Component.onCompleted: {
        root.applySearchVisible();
        root._heightBeforeChange = root.height;
    }

    PageHeader {
        title: root.title
    }

    // The conflict page is never pushed on its own: a page arriving over the
    // user's work during a refresh would be an ambush. The row waits here
    // instead, for as long as anything is unsettled.
    BackgroundItem {
        id: conflictRow

        height: Math.max(Theme.itemSizeSmall, contentRow.height + 2 * Theme.paddingSmall)
        width: parent.width
        visible: root.conflictCount > 0
        onClicked: root.conflictClicked()

        Row {
            id: contentRow

            x: Theme.horizontalPageMargin
            width: parent.width - 2 * Theme.horizontalPageMargin
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.paddingMedium

            HighlightImage {
                id: warningIcon

                anchors.verticalCenter: parent.verticalCenter
                source: "image://theme/icon-m-warning"
                color: Theme.errorColor
                highlighted: conflictRow.highlighted
            }

            Label {
                width: parent.width - warningIcon.width - parent.spacing
                anchors.verticalCenter: parent.verticalCenter
                wrapMode: Text.Wrap
                color: conflictRow.highlighted ? Theme.highlightColor : Theme.errorColor
                font.pixelSize: Theme.fontSizeSmall
                text: qsTr("%n note(s) changed on the server as well", "", root.conflictCount) + " " + qsTr("Tap to resolve.")
            }

        }

    }

    // Which notes are being held shut is the thing the message on its own
    // could never say, so the row names them rather than only counting them.
    BackgroundItem {
        id: lockedRow

        width: parent.width
        visible: root.lockedCount > 0
        onClicked: root.lockedClicked()

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * Theme.horizontalPageMargin
            anchors.verticalCenter: parent.verticalCenter
            truncationMode: TruncationMode.Fade
            color: lockedRow.highlighted ? Theme.highlightColor : Theme.errorColor
            font.pixelSize: Theme.fontSizeSmall
            text: qsTr("%n note(s) locked on the server", "", root.lockedCount)
        }

    }

    SearchField {
        id: searchField

        width: parent.width
        visible: root.searchVisible
        placeholderText: qsTr("Search notes")
        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
        EnterKey.iconSource: "image://theme/icon-m-enter-close"
        EnterKey.onClicked: focus = false
        onTextChanged: root.searchRequested(text)
    }

}
