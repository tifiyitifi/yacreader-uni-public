#include "unified_panel_plan.h"

namespace UnifiedLibrary {

ContentPage contentPage(const PanelInput &input)
{
    // The history is a page of its own over whatever view is on: it owns the content area.
    if (input.historyActive)
        return ContentPage::None;

    // The Trash page is its own list: the content area is the comics waiting in `trash`,
    // never the page of folders the panel would otherwise card.
    if (input.trash)
        return ContentPage::None;

    switch (input.view) {
    case PanelView::AllItems:
        // The comics of the scope are the page: the panel only names it. The list is always
        // recursive - every comic under the scope, whatever folder it sits in. The comics of
        // one folder are a folder page (All directories and the old path browsing), not a
        // shallower all-items list: a non-recursive list would be that page with fewer rows.
        return ContentPage::None;

    case PanelView::AllDirectories:
        // Both scopes list folders that hold comics, so both show them as cards. A single
        // library keeps the meaning of the view instead of falling back to its tree.
        return ContentPage::Folders;

    case PanelView::PathTree:
        // The root of the all-libraries tree is the libraries themselves. One library keeps
        // the path browsing it has always had: its tree opens folders, it does not card them.
        return input.everyLibrary ? ContentPage::Libraries : ContentPage::None;
    }

    return ContentPage::None;
}

PanelPlan planPanel(const PanelInput &input)
{
    PanelPlan plan;

    if (input.view == PanelView::AllItems) {
        // The page is its own list: the panel lists one fake directory row naming it, and the
        // grid is the list. The row is not a folder to open, so it never changes the page. The
        // reading history is shown over the same page, so the row follows what is on screen.
        // The list is recursive by definition (see contentPage): a folder of its own comics is
        // browsed as a folder, never as an all-items list of one level.
        plan.kind = PanelPlan::Kind::AllItemsRow;
        plan.rowNamesHistory = input.historyActive;
        return plan;
    }

    // The Trash page lists one row per library whether the panel is the path tree or the flat
    // list: the row stands for that library's `trash` folder, and the folders of the library
    // may not exist any more, so there is no folder tree to show.
    if (input.trash) {
        plan.kind = PanelPlan::Kind::Directories;
        plan.readDirectories = true;
        plan.includeLibraryRoot = true;
        plan.rootRowNeedsComics = false;
        return plan;
    }

    switch (input.view) {
    case PanelView::AllDirectories:
        // All directories reads every library the scope names: the flat list of the folders
        // that hold comics. A single library only adds its own row when the root holds
        // comics itself.
        plan.kind = PanelPlan::Kind::Directories;
        plan.readDirectories = true;
        plan.includeLibraryRoot = input.everyLibrary;
        plan.rootRowNeedsComics = !input.everyLibrary;
        return plan;

    case PanelView::PathTree:
        break;

    case PanelView::AllItems:
        // returned above
        break;
    }

    if (input.everyLibrary) {
        // The path tree of every library: the libraries are the top folders, so the panel
        // reads the directories model with the library rows.
        plan.kind = PanelPlan::Kind::Directories;
        plan.readDirectories = true;
        plan.includeLibraryRoot = true;
        return plan;
    }

    // The path tree of one library is the folder tree that is loaded: no directory scan, no
    // unified list, the old path browsing.
    plan.kind = PanelPlan::Kind::FolderTree;
    return plan;
}

}
