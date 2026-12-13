import QtQuick 2.0
import Sailfish.Silica 1.0

/*!
    \qmltype MarkdownListItem
    \brief One item of a Markdown list: its marker in a gutter, its text beside it.

    Draws \c marker - the bullet of a list, the number of an ordered item or
    the checkbox of a task - in a column of its own, with \c html hanging
    beside it. An item long enough to wrap lines up under its text rather than
    under its marker, which is the whole reason the two are not one label.
    Numbers are set against the right edge of that column, so the items of a
    numbered list stand in a line however many digits one of them reaches.

    \c indent puts the item a step further in, one step per level of nesting.

    \c task draws a checkbox instead of the marker and makes the whole row a
    tap target reported through \c taskClicked; \c done fills the box in and
    dims the text. A link inside a task keeps its label but is not followed,
    since what a tap on the row means there is a tick. \c readOnly leaves a
    task untappable, the way the note around it is. A plain item draws no tap
    target at all, and its links are re-emitted through \c linkActivated for
    the owner to decide about.

    The component knows nothing of notes or of the network, so it can be
    instantiated on its own.

    \code
    MarkdownListItem {
        width: parent.width
        marker: "\u2022"
        html: "one line of the note"
        onLinkActivated: L.LinkHandler.openOrCopyUrl(link)
    }
    \endcode
*/
Item {
    id: root

    property string marker
    property string html
    property bool task
    property bool done
    property bool readOnly
    property int indent

    signal taskClicked()
    signal linkActivated(string link)

    // A task is a tap target and carries a little room above and below its
    // text; a plain item is exactly as tall as the line it draws, and the room
    // between items is the note's own.
    readonly property real verticalPadding: root.task ? Theme.paddingSmall : 0

    // A task is ticked rather than read, so a link in one goes nowhere.
    function follow(link) {
        if (!root.task)
            root.linkActivated(link);
    }

    width: parent ? parent.width : Screen.width
    height: Math.max(markerLabel.height, textLabel.height) + 2 * root.verticalPadding

    // A measuring stick rather than a width written out in pixels: two digits
    // and their stop is as wide as a number in a note is expected to grow, and
    // the ruler is in the very font the markers are drawn in.
    Label {
        id: ruler

        visible: false
        font.pixelSize: Theme.fontSizeMedium
        text: "88."
    }

    BackgroundItem {
        id: row

        anchors.fill: parent
        visible: root.task
        enabled: !root.readOnly
        onClicked: root.taskClicked()
    }

    Label {
        id: markerLabel

        x: Theme.horizontalPageMargin + root.indent * Theme.paddingLarge
        y: root.verticalPadding
        width: ruler.width
        horizontalAlignment: Text.AlignRight
        color: row.highlighted ? Theme.highlightColor
                               : (root.done ? Theme.secondaryColor : Theme.primaryColor)
        text: root.task ? (root.done ? "\u2611" : "\u2610") : root.marker
    }

    Label {
        id: textLabel

        x: markerLabel.x + markerLabel.width + Theme.paddingSmall
        y: root.verticalPadding
        width: root.width - x - Theme.horizontalPageMargin
        wrapMode: Text.WordWrap
        textFormat: Text.RichText
        color: row.highlighted ? Theme.highlightColor
                               : (root.task && root.done ? Theme.secondaryColor : Theme.primaryColor)
        linkColor: Theme.highlightColor
        text: root.html
        onLinkActivated: root.follow(link)
    }

}
