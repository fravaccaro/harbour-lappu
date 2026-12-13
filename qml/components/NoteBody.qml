import "../notes/NoteFormat.js" as Format
import QtQuick 2.0
import Sailfish.Silica 1.0

/*!
    \brief Read-only markdown preview whose task lines are tappable.

    Renders \c content as a run of blocks. A task line - any of \c {- [ ] },
    \c {* [x] } or \c {+ [ ] } - becomes a full-width tap target, a heading is
    set in its own size, a quote gets a bar beside it, a fenced code block is
    drawn as code and a GitHub-style table as a grid; every other line becomes
    rich text. An item of a list - a bullet, the number of an ordered item or
    a task's checkbox - is drawn in a gutter of its own with its text beside
    it, so a line that wraps lines up under its text, and a nested item is set
    a step further in for each level it was written at.

    A list is given room above and below as a whole while its own items are
    only nudged apart, and a heading is given room above and beyond it, except
    at the very top of the note, where there is nothing to be parted from.

    A footnote reference - \c {[^1]} - is drawn as the number its note was
    given, and the notes themselves are gathered under a rule at the foot of
    the body, however they were scattered through the text. Tapping a
    reference does nothing: it points inside the note, so it is never
    reported through \c linkActivated.

    The component never rewrites the text itself: it reports the line of the
    tapped task through \c taskClicked so the owner can flip that line. A
    table or a code block stands for several lines at once, so that number is
    the line within \c content rather than the row it was drawn in.

    Task rows are disabled while \c readOnly is true.

    A note carries its whole text, its name being the file's rather than the
    text's, so every line is drawn, including a first line that repeats the
    name the owner may be showing above the body.

    \code
    NoteBody {
        width: parent.width
        content: note.content
        readOnly: note.readOnly
        onTaskClicked: store.toggleTask(note.noteId, lineIndex)
        onLinkActivated: L.LinkHandler.openOrCopyUrl(link)
    }
    \endcode
*/
Column {
    id: root

    property string content
    property bool readOnly

    signal taskClicked(int lineIndex)
    signal linkActivated(string link)

    // A footnote mark points inside the note itself, so it is answered here
    // rather than offered to the owner: there is no address to open.
    function followLink(link) {
        if (String(link).indexOf("footnote:") !== 0)
            root.linkActivated(link);

    }

    function rebuild() {
        var rows = Format.previewBlocks(root.content);
        lineModel.clear();
        for (var i = 0; i < rows.length; ++i) lineModel.append(rows[i])
    }

    // A heading is told apart by size as much as by weight. Past the second
    // level there is no size left to give one, so the rest read as bold.
    function headingSize(level) {
        if (level === 1)
            return Theme.fontSizeExtraLarge;

        return level === 2 ? Theme.fontSizeLarge : Theme.fontSizeMedium;
    }

    // What a row asked for above it, as the row named it: a little between the
    // items of one list, the room a list and a heading are set apart by.
    function gapOf(gap) {
        if (gap === "small")
            return Theme.paddingSmall;

        return gap === "medium" ? Theme.paddingMedium : 0;
    }

    onContentChanged: root.rebuild()
    Component.onCompleted: root.rebuild()

    Repeater {

        model: ListModel {
            id: lineModel
        }

        delegate: Column {
            width: root.width

            // The room this row asked for, as a row of its own rather than as
            // a margin: a Column positions its children, so nothing here can
            // move itself.
            Item {
                width: parent.width
                height: root.gapOf(gapBefore)
            }

            // A bullet, a number and a checkbox are one layout: the marker in
            // a gutter and the text hanging beside it.
            MarkdownListItem {
                width: parent.width
                visible: model.kind === "bullet" || model.kind === "ordered" || model.kind === "task"
                marker: model.marker
                html: model.html
                task: model.kind === "task"
                done: model.done
                readOnly: root.readOnly
                indent: model.indent
                onTaskClicked: root.taskClicked(model.lineIndex)
                onLinkActivated: root.followLink(link)
            }

            // Prose and a heading are one label: a heading differs only in the
            // weight and size it is set in.
            Label {
                x: Theme.horizontalPageMargin + indent * Theme.paddingLarge
                width: parent.width - x - Theme.horizontalPageMargin
                visible: kind === "text" || kind === "heading"
                wrapMode: Text.WordWrap
                textFormat: Text.RichText
                font.bold: kind === "heading"
                font.pixelSize: kind === "heading" ? root.headingSize(level) : Theme.fontSizeMedium
                color: Theme.primaryColor
                linkColor: Theme.highlightColor
                text: html
                onLinkActivated: root.followLink(link)
            }

            // A quote is marked by a bar beside it rather than by the > it was
            // written with. The row is exactly as tall as its text, so the
            // bars of a quote running over several lines join into one.
            Item {
                width: parent.width
                height: quoteText.height
                visible: kind === "quote"

                Rectangle {
                    id: quoteBar

                    x: Theme.horizontalPageMargin + indent * Theme.paddingLarge
                    width: Math.round(Theme.paddingSmall / 3)
                    height: parent.height
                    color: Theme.secondaryColor
                    opacity: 0.6
                }

                Label {
                    id: quoteText

                    x: quoteBar.x + quoteBar.width + Theme.paddingMedium
                    width: parent.width - x - Theme.horizontalPageMargin
                    wrapMode: Text.WordWrap
                    textFormat: Text.RichText
                    color: Theme.secondaryColor
                    linkColor: Theme.highlightColor
                    text: html
                    onLinkActivated: root.followLink(link)
                }

            }

            // What follows the rule is no longer the note being read but the
            // asides to it, so the two are parted by a line rather than by a
            // gap, which a note with blank lines of its own would not show.
            Item {
                width: parent.width
                height: Theme.paddingLarge * 2
                visible: kind === "rule"

                Separator {
                    width: parent.width - 2 * Theme.horizontalPageMargin
                    anchors.centerIn: parent
                    color: Theme.secondaryColor
                    horizontalAlignment: Qt.AlignHCenter
                }

            }

            // A footnote stands under the body, set smaller and dimmer than
            // what refers to it, and opens with the number the mark shows.
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - x - Theme.horizontalPageMargin
                visible: kind === "footnote"
                wrapMode: Text.WordWrap
                textFormat: Text.RichText
                font.pixelSize: Theme.fontSizeSmall
                color: Theme.secondaryColor
                linkColor: Theme.highlightColor
                text: html
                onLinkActivated: root.followLink(link)
            }

            // Loaded rather than hidden, unlike the rows above: a grid is a
            // heavier thing to build than a label, and a note of a hundred
            // lines would otherwise carry a hundred of them.
            Loader {
                width: root.width
                active: kind === "table"

                sourceComponent: Component {
                    MarkdownTable {
                        width: root.width
                        content: block
                        onLinkActivated: root.followLink(link)
                    }

                }

            }

            Loader {
                width: root.width
                active: kind === "code"

                sourceComponent: Component {
                    MarkdownCode {
                        width: root.width
                        content: block
                    }

                }

            }

            Item {
                width: 1
                height: Theme.paddingMedium
                visible: kind === "blank"
            }

        }

    }

}
