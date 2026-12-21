#ifndef UNIFIED_PANEL_PLAN_H
#define UNIFIED_PANEL_PLAN_H

namespace UnifiedLibrary {

// The three ways the folder panel lists where the comics are. The window maps its
// YACReader::FolderPanelMode to this enum: this library is also linked by the headless
// server, so it must not include the GUI headers to name a folder panel.
enum class PanelView {
    PathTree = 0,
    AllDirectories = 1,
    AllItems = 2
};

// What the panel is asked to show.
struct PanelInput {
    PanelView view = PanelView::PathTree;
    // the scope of the library panel is every library
    bool everyLibrary = true;
    // the reading history page is on screen, above the view
    bool historyActive = false;
    // the Trash page is on screen: the panel lists the comics waiting in each library's
    // `trash` folder, so a library row is a trash row and there is no folder tree to show
    bool trash = false;
};

// What attaching the panel has to do. Every rule that decides the shape of the folder panel
// is answered here, so the window only executes the plan and the rules can be tested without
// a window.
//
// The library root row of the single-library flat view is not decided here: the model builds
// it while it reads the library, and whether the root holds comics is what decides it. That
// keeps the row with the rows it belongs to instead of making the window post-process them.
struct PanelPlan {
    enum class Kind {
        // the folder tree of the loaded library: the path browsing of a single library
        FolderTree,
        // the directories model: libraries as expandable folders, in any scope
        Directories,
        // one fake directory row naming the page: the all-items list lives in the content
        // area, and the row is a place in the panel rather than a folder to open
        AllItemsRow
    };

    Kind kind = Kind::FolderTree;
    // the row names the reading history instead of the all-items list
    bool rowNamesHistory = false;
    // the directories model has to be read before the view can show it
    bool readDirectories = false;
    // the scope names the libraries: a single library does not repeat its name row
    bool includeLibraryRoot = true;
    // only a single-library flat list can leave the library root row out: the all-libraries
    // list keeps the library name as the header of each group
    bool rootRowNeedsComics = false;

    bool showsFolders() const { return kind != Kind::AllItemsRow; }
};

// What the content area shows when the folder panel is at its root. The panel lists where the
// folders are; the page is that same list as cards, so a view that browses folders also
// browses them on the right. The all-items list is its own page and keeps the comics there.
enum class ContentPage {
    // the content area shows a folder, or the all-items list: nothing to build here
    None,
    // every library as a card: the root of the all-libraries path tree
    Libraries,
    // every folder of the scope that holds comics, as a card
    Folders
};

ContentPage contentPage(const PanelInput &input);

PanelPlan planPanel(const PanelInput &input);

}

#endif // UNIFIED_PANEL_PLAN_H
