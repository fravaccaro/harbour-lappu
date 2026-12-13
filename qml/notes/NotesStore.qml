import "NoteFormat.js" as Format
import QtQuick 2.0

QtObject {
    id: store

    property string filterKind: "all"
    property string filterCategory: ""
    // The tag the notes are being filtered by, as its path.
    property string filterTag: ""
    property string searchText: ""
    // The tags of every tagged note, by id. Kept as a plain map rather than
    // in the rows, which hold one value per field.
    property var noteTags: ({
    })
    // The folders the server listed, as paths. Empty wherever the server
    // cannot be asked, which leaves the categories to the notes alone.
    property var serverFolders: []
    // The session keeps the order, so it is still there after a restart.
    property string sortMode: Lappu.sortMode
    property bool busy: false
    // The session keeps the pin, so it is still there after a restart.
    property int pinnedNoteId: Lappu.coverNoteId
    // Kept as plain properties so the cover follows edits to the pinned note.
    property string pinnedTitle: ""
    property string pinnedText: ""
    property int favoriteCount: 0
    property int uncategorizedCount: 0
    property string listTitle: qsTr("All")
    property ListModel allNotes
    property ListModel visibleNotes
    property ListModel categories
    property ListModel tags

    function categoryLabel(category) {
        return Format.categoryLabel(category);
    }

    // A folder is named by its own last step where the tree above it is
    // drawn, and by its whole path where it stands alone, as in a title.
    function leafLabel(category) {
        return Format.leafName(category);
    }

    function tagLabel(path) {
        return Format.pathLabel(path);
    }

    // Answered from the map the store holds rather than asked of the session
    // note by note: the filter runs over every note each time the list is
    // rebuilt, which is no place for a query apiece.
    function noteHasTag(noteId, path) {
        var carried = noteTags[noteId];
        return carried ? carried.indexOf(path) >= 0 : false;
    }

    function tagPaths() {
        var paths = [];
        for (var i = 0; i < tags.count; ++i) paths.push(tags.get(i).path)
        return paths;
    }

    function starredTitle(title, favorite) {
        return Format.starredTitle(title, favorite);
    }

    function filterTitle() {
        if (filterKind === "favorites")
            return qsTr("Favorites");

        if (filterKind === "uncategorized")
            return qsTr("Uncategorized");

        if (filterKind === "category")
            return categoryLabel(filterCategory);

        if (filterKind === "tag")
            return tagLabel(filterTag);

        return qsTr("All");
    }

    function relativeTime(modified) {
        var sec = Math.floor(Date.now() / 1000) - modified;
        if (sec < 45)
            return qsTr("Just now");

        if (sec < 3600)
            return qsTr("%n minute(s) ago", "", Math.max(1, Math.floor(sec / 60)));

        if (sec < 86400)
            return qsTr("%n hour(s) ago", "", Math.max(1, Math.floor(sec / 3600)));

        if (sec < 172800)
            return qsTr("Yesterday");

        return qsTr("%n day(s) ago", "", Math.floor(sec / 86400));
    }

    function indexOfId(noteId) {
        for (var i = 0; i < allNotes.count; ++i) {
            if (allNotes.get(i).noteId === noteId)
                return i;

        }
        return -1;
    }

    function noteById(noteId) {
        var i = indexOfId(noteId);
        return i < 0 ? null : allNotes.get(i);
    }

    function countFavorites() {
        return countWhere(function(n) {
            return n.favorite;
        });
    }

    function countUncategorized() {
        return countWhere(function(n) {
            return n.category === "";
        });
    }

    function countWhere(match) {
        var n = 0;
        for (var i = 0; i < allNotes.count; ++i) {
            if (match(allNotes.get(i)))
                n++;

        }
        return n;
    }

    function countCategory(name) {
        return countWhere(function(n) {
            return n.category === name;
        });
    }

    function noteMatches(note) {
        if (filterKind === "favorites" && !note.favorite)
            return false;

        if (filterKind === "uncategorized" && note.category !== "")
            return false;

        if (filterKind === "category" && note.category !== filterCategory)
            return false;

        if (filterKind === "tag" && !noteHasTag(note.noteId, filterTag))
            return false;

        return searchHits(note);
    }

    function searchHits(note) {
        if (searchText === "")
            return true;

        var q = searchText.toLowerCase();
        var hay = (note.title + " " + note.content).toLowerCase();
        return hay.indexOf(q) >= 0;
    }

    function compareNotes(a, b) {
        if (a.favorite !== b.favorite)
            return a.favorite ? -1 : 1;

        if (sortMode === "title")
            return compareTitles(a, b);

        return b.modified - a.modified;
    }

    function compareTitles(a, b) {
        var ta = a.title.toLowerCase();
        var tb = b.title.toLowerCase();
        if (ta < tb)
            return -1;

        if (ta > tb)
            return 1;

        return 0;
    }

    function snapshot(note) {
        return {
            "noteId": note.noteId,
            "title": note.title,
            "content": note.content,
            "category": note.category,
            "favorite": note.favorite,
            "modified": note.modified,
            "readOnly": note.readOnly,
            "dirty": note.dirty,
            "excerpt": Format.excerpt(note.content),
            "categoryLabel": Format.categoryLabel(note.category)
        };
    }

    function matchingRows() {
        var rows = [];
        for (var i = 0; i < allNotes.count; ++i) {
            var note = allNotes.get(i);
            if (noteMatches(note))
                rows.push(snapshot(note));

        }
        rows.sort(compareNotes);
        return rows;
    }

    function reloadVisible() {
        syncRows(matchingRows());
    }

    // Rows are matched by id and set in place, never cleared: a row the user
    // is deleting carries its own remorse inside its delegate, and rebuilding
    // the list would destroy that countdown before it could run.
    function syncRows(rows) {
        for (var i = 0; i < rows.length; ++i) {
            var at = indexOfRow(rows[i].noteId, i);
            if (at < 0) {
                visibleNotes.insert(i, rows[i]);
            } else {
                if (at !== i)
                    visibleNotes.move(at, i, 1);

                visibleNotes.set(i, rows[i]);
            }
        }
        if (visibleNotes.count > rows.length)
            visibleNotes.remove(rows.length, visibleNotes.count - rows.length);

    }

    function indexOfRow(noteId, from) {
        for (var i = from; i < visibleNotes.count; ++i) {
            if (visibleNotes.get(i).noteId === noteId)
                return i;

        }
        return -1;
    }

    // Every folder there is to show: the ones the notes name, the ones those
    // lie under, and the ones the server listed - which is where a folder
    // holding no note comes from, nothing here being able to name one.
    function namedCategories(map) {
        var seen = {
        };
        for (var key in map) addPath(seen, key)
        for (var i = 0; i < serverFolders.length; ++i) addPath(seen, serverFolders[i])
        var names = [];
        for (var path in seen) names.push(path)
        names.sort(Format.comparePaths);
        return names;
    }

    function addPath(seen, path) {
        if (path === "")
            return ;

        var above = Format.ancestorsOf(path);
        for (var i = 0; i < above.length; ++i) seen[above[i]] = true
        seen[path] = true;
    }

    function rebuildCategories() {
        var map = categoryCounts();
        var names = namedCategories(map);
        categories.clear();
        for (var i = 0; i < names.length; ++i) categories.append({
            "name": names[i],
            "count": map[names[i]] || 0,
            "depth": Format.depthOf(names[i])
        })
    }

    function categoryCounts() {
        var map = {
        };
        for (var i = 0; i < allNotes.count; ++i) {
            var cat = allNotes.get(i).category;
            if (cat !== "")
                map[cat] = (map[cat] || 0) + 1;

        }
        return map;
    }

    function categoryNames() {
        var names = [];
        for (var i = 0; i < categories.count; ++i) names.push(categories.get(i).name)
        return names;
    }

    function rebuildTags() {
        var rows = Lappu.tags();
        tags.clear();
        for (var i = 0; i < rows.length; ++i) tags.append(rows[i])
    }

    function refreshLists() {
        rebuildCategories();
        reloadVisible();
        favoriteCount = countFavorites();
        uncategorizedCount = countUncategorized();
        applyPinned();
    }

    // One name is passed whatever is being filtered by, and the view it does
    // not belong to is cleared, so a tag view does not keep the category the
    // one before it was showing.
    function setFilter(kind, name) {
        filterKind = kind;
        filterCategory = kind === "category" ? (name || "") : "";
        filterTag = kind === "tag" ? (name || "") : "";
        listTitle = filterTitle();
        reloadVisible();
    }

    // Only one note sits on the cover, so pinning another replaces the pin.
    function pinNote(noteId) {
        Lappu.coverNoteId = noteId;
    }

    function unpinNote() {
        Lappu.coverNoteId = 0;
    }

    function pinnedNote() {
        return pinnedNoteId === 0 ? null : noteById(pinnedNoteId);
    }

    function applyPinned() {
        var note = pinnedNote();
        pinnedTitle = note ? note.title : "";
        pinnedText = note ? Format.plainText(note.content) : "";
    }

    function toggleTask(noteId, lineIndex) {
        var note = noteById(noteId);
        if (!note || note.readOnly)
            return ;

        var content = flipLine(note.content, lineIndex);
        if (content !== null)
            saveNote(noteId, note.title, content, note.category, note.favorite);

    }

    // Returns null when that line carries no task marker, so the caller can
    // leave the note untouched.
    function flipLine(content, lineIndex) {
        var lines = String(content).split("\n");
        if (lineIndex < 0 || lineIndex >= lines.length)
            return null;

        var flipped = flipTaskLine(lines[lineIndex]);
        if (flipped === null)
            return null;

        lines[lineIndex] = flipped;
        return lines.join("\n");
    }

    function flipTaskLine(line) {
        var task = Format.parseTask(line);
        if (!task)
            return null;

        return String(line).replace(/\[[ xX]\]/, task.done ? "[ ]" : "[x]");
    }

    // The session owns the notes, so an edit is handed to it and comes back
    // through ingest(); nothing is written into allNotes here.
    function toggleFavorite(noteId) {
        var note = noteById(noteId);
        if (note)
            Lappu.setFavorite(noteId, !note.favorite);

    }

    function removeNote(noteId) {
        if (noteId === pinnedNoteId)
            unpinNote();

        Lappu.deleteNote(noteId);
    }

    // Letting go of an edit the server never took is handed over like every
    // other change to a note: the store writes nothing itself.
    function discardLocal(noteId) {
        Lappu.discardLocal(noteId);
    }

    // The title is the note's name and is passed in rather than worked out, so
    // an edit that was not meant to rename the note does not. The id the note
    // was saved under is answered with, which for a new note is the one it
    // borrows until the server names it.
    // base is the version the text was written from. Only an editor that was
    // left open has one to give: every other writer here works from the row as
    // it stands, which is the version the cache holds.
    function saveNote(noteId, title, content, category, favorite, base) {
        return Lappu.saveNote(noteId, title, content, category, favorite, base || "");
    }

    // The tags of a note are not part of it: they live in the tag database of
    // the note folder, so they are set on their own and not by a save.
    function saveTags(noteId, paths) {
        Lappu.setNoteTags(noteId, paths);
    }

    // Takes the notes the session keeps, each already keyed the way the rows
    // of allNotes are named.
    function ingest(list) {
        allNotes.clear();
        for (var i = 0; i < list.length; ++i) allNotes.append(list[i])
        refreshLists();
    }

    // The tags travel apart from the notes, so they are taken apart from
    // them: a tag set here and a tag read from the server both arrive this
    // way, and the notes on show follow either.
    function ingestTags() {
        noteTags = Lappu.noteTags();
        rebuildTags();
        reloadVisible();
    }

    // The folders arrive apart from the notes as well, and say only which
    // ones there are: the notes on show and the counts beside each folder
    // are worked out here either way.
    function ingestFolders() {
        serverFolders = Lappu.folders();
        rebuildCategories();
    }

    onSearchTextChanged: reloadVisible()
    onSortModeChanged: reloadVisible()
    onPinnedNoteIdChanged: applyPinned()

    allNotes: ListModel {
    }

    visibleNotes: ListModel {
    }

    categories: ListModel {
    }

    tags: ListModel {
    }

}
