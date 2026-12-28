#include "feature_guide.h"

#include "shortcuts_manager.h"

#include <QCoreApplication>
#include <QList>
#include <QStringList>

#include <initializer_list>

namespace YACReader {
namespace {

// Gives the strings of the guide their own translation context, so they are easy to find in
// the .ts files and do not collide with the window's own labels.
class GuideText
{
    Q_DECLARE_TR_FUNCTIONS(FeatureGuide)
};

struct Row {
    // The ShortcutsManager ids whose current keys are shown, in order. Empty when `keys` is
    // literal (a gesture or an option that has no action behind it).
    QList<const char *> actionIds;
    QString keys;
    // The feature and what it does, as one small HTML fragment: "<b>Name</b><br/>text".
    QString text;
};

struct Section {
    QString title;
    QList<Row> rows;
};

Row action(std::initializer_list<const char *> ids, const QString &text)
{
    Row row;
    row.actionIds = QList<const char *>(ids);
    row.text = text;
    return row;
}

// A gesture or an option that has no QAction behind it: the key is written here.
Row gesture(const QString &keys, const QString &text)
{
    Row row;
    row.keys = keys;
    row.text = text;
    return row;
}

QString currentKey(const char *id)
{
    const QString key = ShortcutsManager::getShortcutsManager().getShortcut(QString::fromLatin1(id));
    return key.isEmpty() ? GuideText::tr("no key") : ShortcutsManager::displayText(key, QString::fromLatin1(id));
}

QList<Section> sections()
{
    QList<Section> sections;

    sections.append({ GuideText::tr("Opening comics"),
                      {
                              action({ OPEN_ACTION_Y },
                                     GuideText::tr("<b>Open a comic</b><br/>Pick a comic archive or a PDF.")),
                              action({ OPEN_FOLDER_ACTION_Y },
                                     GuideText::tr("<b>Open a folder</b><br/>Read the images of a folder as one comic, in "
                                                   "name order.")),
                              action({ OPEN_LATEST_COMIC_Y },
                                     GuideText::tr("<b>Continue the last comic</b><br/>Come back to what was read last.")),
                              action({ OPEN_PREVIOUS_COMIC_ACTION_Y, OPEN_NEXT_COMIC_ACTION_Y },
                                     GuideText::tr("<b>Previous and next comic</b><br/>Move through the list the current "
                                                   "comic belongs to.")),
                              action({ OPEN_PREVIOUS_COMIC_NEW_WINDOW_ACTION_Y, OPEN_NEXT_COMIC_NEW_WINDOW_ACTION_Y },
                                     GuideText::tr("<b>Previous and next comic in a new window</b><br/>Open the "
                                                   "neighbour without leaving the comic on screen.")),
                              action({ OPEN_RANDOM_COMIC_ACTION_Y, OPEN_RANDOM_COMIC_NEW_WINDOW_ACTION_Y },
                                     GuideText::tr("<b>Random comic</b><br/>Jump to another comic of the same list, here "
                                                   "or in a window of its own. Unread and recently updated comics are "
                                                   "picked most often, recently random picks are reduced, and the "
                                                   "weights, window, history and uniform mode are in Options.")),
                              gesture(GuideText::tr("drag and drop"),
                                      GuideText::tr("<b>Drop a file or a folder on the window</b><br/>The same as opening "
                                                    "it, without the dialog.")),
                      } });

    sections.append({ GuideText::tr("Reading"),
                      {
                              action({ PREV_ACTION_Y, NEXT_ACTION_Y },
                                     GuideText::tr("<b>Previous and next page</b><br/>In manga mode the arrow keys keep "
                                                   "their direction on screen.")),
                              action({ GO_TO_PAGE_ACTION_Y },
                                     GuideText::tr("<b>Go to a page</b><br/>Type the page number instead of turning "
                                                   "pages.")),
                              action({ GO_TO_FIRST_PAGE_ACTION_Y, GO_TO_LAST_PAGE_ACTION_Y },
                                     GuideText::tr("<b>First and last page</b><br/>Jump to either end of the comic.")),
                              action({ AUTO_SCROLL_FORWARD_ACTION_Y, AUTO_SCROLL_BACKWARD_ACTION_Y },
                                     GuideText::tr("<b>Auto scroll</b><br/>Scroll without holding a key; the same key "
                                                   "stops it.")),
                              action({ MOVE_DOWN_ACTION_Y, MOVE_UP_ACTION_Y, MOVE_LEFT_ACTION_Y, MOVE_RIGHT_ACTION_Y },
                                     GuideText::tr("<b>Move the page</b><br/>Pan a page that is larger than the "
                                                   "window.")),
                              action({ CONTINUOUS_SCROLL_ACTION_Y },
                                     GuideText::tr("<b>Continuous scroll</b><br/>Read a long strip as one column "
                                                   "instead of page by page.")),
                              action({ SHOW_HISTORY_PANEL_ACTION_Y },
                                     GuideText::tr("<b>Reading history</b><br/>The comics that were read, newest "
                                                   "first; pick one to go back to it.")),
                      } });

    sections.append({ GuideText::tr("Page display"),
                      {
                              action({ ADJUST_WIDTH_ACTION_Y, ADJUST_HEIGHT_ACTION_Y },
                                     GuideText::tr("<b>Fit to width or to height</b><br/>The page fills the window from "
                                                   "side to side or from top to bottom.")),
                              action({ CHANGE_FIT_ACTION_Y },
                                     GuideText::tr("<b>Switch between the two fits</b><br/>One key for both, without "
                                                   "going through the toolbar.")),
                              action({ FIT_TO_PAGE_ACTION_Y },
                                     GuideText::tr("<b>Fit to page</b><br/>The whole page is visible, whatever the "
                                                   "window shape. In a comparison both panes follow the fit mode.")),
                              action({ ADJUST_TO_FULL_SIZE_ACTION_Y },
                                     GuideText::tr("<b>Full size</b><br/>Show the page at its real size and scroll it.")),
                              action({ ZOOM_PLUS_ACTION_Y, ZOOM_MINUS_ACTION_Y },
                                     GuideText::tr("<b>Zoom in and out</b><br/>Enlarges or shrinks the page around the "
                                                   "centre of the view.")),
                              action({ RESET_ZOOM_ACTION_Y },
                                     GuideText::tr("<b>Reset zoom</b><br/>Back to the fit mode that is configured.")),
                              action({ LEFT_ROTATION_ACTION_Y, RIGHT_ROTATION_ACTION_Y },
                                     GuideText::tr("<b>Rotate the page</b><br/>Useful for scans that were stored "
                                                   "sideways.")),
                              action({ DOUBLE_PAGE_ACTION_Y, DOUBLE_MANGA_PAGE_ACTION_Y },
                                     GuideText::tr("<b>Double page, and manga order</b><br/>Two pages side by side, left "
                                                   "to right or right to left.")),
                              action({ SPREAD_JOIN_ACTION_Y },
                                     GuideText::tr("<b>Join manga spreads</b><br/>Join the two halves of a spread that "
                                                   "was stored as two pages, left to right or right to left. The scan runs in the "
                                                   "background with low priority; its progress, the sensitivity and the manual "
                                                   "corrections are in the cross-page block of the tool window, which the scan brings up over the page and keeps there for the corrections. "
                                                   "Its two automatic join switches, one for paged reading and one "
                                                   "for continuous scroll, are both on the block whatever reading mode "
                                                   "is showing and are also in the options. The scan follows the switch "
                                                   "of the reading mode on screen: turning it off stops that mode's scan "
                                                   "and automatic pairs but keeps the manual joins; open the block with "
                                                   "its key or the View menu to join a pair by hand without a scan. "
                                                   "Sensitivity sets how eager the automatic joining is: "
                                                   "Strict misses more spreads, Loose joins doubtful pages, Balanced is the "
                                                   "default. The scan is stored with the book, so opening it again does "
                                                   "not read the pages again.")),
                              action({ SPREAD_RESCAN_ACTION_Y },
                                     GuideText::tr("<b>Measure spreads again</b><br/>Forget the stored scan of the open "
                                                   "comic and measure it again. The manual corrections are kept: they "
                                                   "are yours, not the scan's.")),
                              gesture(GuideText::tr("the cross-page block"),
                                      GuideText::tr("<b>Correct a pair by hand</b><br/>The block joins the page on "
                                                    "screen with the next one, with this page on the left or on the right, and "
                                                    "marks a pair as not a spread. The corrections work with the automatic join off too, measuring the pair without a scan. Pressing the direction that is already "
                                                    "joined by hand drops the verdict and lets the scan decide again. A pair "
                                                    "the automatic check could not measure - its inner edges carry no artwork, "
                                                    "as when a scan lost the middle of a spread - is joined this way, and the "
                                                    "direction is the reader's choice.")),
                              action({ SPREAD_PANEL_ACTION_Y },
                                     GuideText::tr("<b>Show or hide the cross-page tools</b><br/>They are a block of the tool window, "
                                                   "brought up by the scan and kept for the corrections; "
                                                   "the window's × hides it until this key or the View menu brings it back.")),
                              action({ SHOW_INFO_ACTION_Y },
                                     GuideText::tr("<b>Page information</b><br/>The page number, the name of the page's "
                                                   "file and the time on the page.")),
                              action({ TOGGLE_FULL_SCREEN_ACTION_Y, TOGGLE_TOOL_BARS_ACTION_Y },
                                     GuideText::tr("<b>Full screen and toolbars</b><br/>The page takes the whole screen; "
                                                   "the toolbars can be hidden on their own.")),
                      } });

    // The two compare keys keep their bindings; the layout decides what they do, so the guide
    // spells out the pair in the order the reader currently has it.
    const bool compareToggleCloses =
            ShortcutsManager::getShortcutsManager().compareKeysLayout() == CompareKeysLayout::ToggleAndSwitch;

    sections.append({ GuideText::tr("Two comics side by side"),
                      {
                              action({ COMPARE_MARK_ACTION_Y },
                                     compareToggleCloses
                                             ? GuideText::tr("<b>Open or close the comparison</b><br/>"
                                                             "The comic on screen goes on the left and the next comic of "
                                                             "its list on the right. Pressed again, it leaves the view "
                                                             "and keeps the comic of the pane with the keyboard.")
                                             : GuideText::tr("<b>Open the comparison, or change the pane with the keyboard</b><br/>"
                                                             "The comic on screen goes on the left and the next comic of its list "
                                                             "on the right. Pressed again, the keyboard moves to the other pane.")),
                              action({ COMPARE_LINK_ACTION_Y },
                                     GuideText::tr("<b>Link the pages</b><br/>Off when the comparison opens, so the "
                                                   "second comic can be changed first. Turned on, the two pages keep "
                                                   "the distance they have at that moment and both move on every page "
                                                   "turn, so a pair chosen on purpose stays together.")),
                              gesture(GuideText::tr("spread join / webtoon slicing"),
                                      GuideText::tr("<b>One page per pane</b><br/>Joining spreads and slicing webtoons "
                                                    "are off while the two panes are compared, so a page number means "
                                                    "the same thing on both sides. Both switches come back when the "
                                                    "comparison closes.")),
                              gesture(GuideText::tr("View > Comparison tools"),
                                      GuideText::tr("<b>The side panel of the comparison</b><br/>Link, swap and the "
                                                    "two comparison keys are the first two rows of the panel beside the "
                                                    "pages: the page of each pane, then the four tools as a two-column "
                                                    "keypad that fills the width of the panel, each with its name over "
                                                    "the key that runs it. Under them, the switch Leave after a delete "
                                                    "closes the comparison on the comic that is left when a comic is "
                                                    "deleted. The panel takes its own column, so the tools "
                                                    "never cover the artwork; hiding the main toolbars leaves it on "
                                                    "screen, and the choice is kept for the next comparison in the same "
                                                    "window.")),
                              gesture(GuideText::tr("click a pane / right click > Give the keyboard to this pane"),
                                      GuideText::tr("<b>Choose the pane that takes the keys</b><br/>A click on either "
                                                    "page gives it the keyboard, and its bulb lights up. The pane menu "
                                                    "does the same while the two panes are open.")),
                              action({ COMPARE_SWAP_ACTION_Y },
                                     GuideText::tr("<b>Swap the two comics</b><br/>Each comic keeps its page, and the "
                                                   "keyboard follows the comic to the other half.")),
                              action({ COMPARE_EXIT_ACTION_Y },
                                     compareToggleCloses
                                             ? GuideText::tr("<b>Give the keyboard to the other pane</b><br/>The two "
                                                             "comics stay where they are; only the pane that takes the keys "
                                                             "changes, and its bulb lights up.")
                                             : GuideText::tr("<b>Leave the comparison</b><br/>The comic of the pane with the "
                                                             "keyboard stays on screen.")),
                              action({ OPEN_PREVIOUS_COMIC_ACTION_Y, OPEN_NEXT_COMIC_ACTION_Y },
                                     GuideText::tr("<b>Change the comic of the focused pane</b><br/>Only while the "
                                                   "pages are unlinked: linked pages belong to one comic each, so the "
                                                   "link has to be turned off first.")),
                              action({ DELETE_COMIC_ACTION_Y },
                                     GuideText::tr("<b>Delete the comic of the focused pane</b><br/>The pane opens the "
                                                   "next comic of its list; an empty list leaves the pane showing "
                                                   "'No comic' and the key that leaves the comparison.")),
                              action({ OPEN_RANDOM_COMIC_ACTION_Y },
                                     GuideText::tr("<b>Random comic in the focused pane</b><br/>The other pane keeps its "
                                                   "comic and its page.")),
                              gesture(GuideText::tr("bulb / link"),
                                      GuideText::tr("<b>Which pane has the keyboard, and the page link</b><br/>The bulb "
                                                    "marks the pane that takes the keys. The two rings on the other pane "
                                                    "show the link state and are also a button: clicking them is the "
                                                    "same as the link key. With two different comics, a blue frame "
                                                    "marks the page of the pane that has the keys. When both panes show "
                                                    "the same comic, one red frame encloses both pages and one title "
                                                    "spans the divider, naming the file between two same-comic marks.")),
                              gesture(GuideText::tr("page > picture with a cross or a check"),
                                      GuideText::tr("<b>Mark the page of a pane</b><br/>Under the bulb and the link of "
                                                    "each page, a small picture marks that page: the picture with a "
                                                    "cross means it is marked for deletion, the picture with a check "
                                                    "means it is marked to keep. Clicking the crossed picture again "
                                                    "takes the deletion mark back; clicking the check turns the kept "
                                                    "page into a deleted one. The pictures are the same marks as the "
                                                    "panel's 1/2 and 4/5, and one picture only covers the page it sits "
                                                    "on. The right-click menu of each pane also marks that page or its "
                                                    "whole comic to keep, or its current page for deletion.")),
                              gesture(GuideText::tr("panel > \u27f3"),
                                      GuideText::tr("<b>Find the pages the two comics share</b><br/>Compares every page "
                                                    "of one book with every page of the other and keeps the pairs that are "
                                                    "close enough. A page cropped or margined a little is compared again "
                                                    "at a few small offsets before it is dropped, which keeps a slightly "
                                                    "different crop paired; the detection settings can turn that off. "
                                                    "Nothing is compared by itself: the run starts here and "
                                                    "on no other key. Two panes showing the same file are not compared. "
                                                    "The panel shows the progress and stops a run when asked.")),
                              gesture(GuideText::tr("panel > \u2699 > Profile"),
                                      GuideText::tr("<b>How close two pages have to be</b><br/><b>Manga</b> is "
                                                    "the default: it finds the same pages in two editions, scans or "
                                                    "translations of a book, where the lettering and the retouching "
                                                    "differ. <b>AntiDupl</b> pairs only pages that are almost the "
                                                    "same image. The profile is the first row of the detection "
                                                    "dialog; choosing one fills in its values, and moving any of them "
                                                    "selects <b>Custom</b>. The way the list is shown is not part "
                                                    "of the profile.")),
                              gesture(GuideText::tr("panel > \u2699"),
                                      GuideText::tr("<b>The analysis and the differences</b><br/>The actions, the "
                                                    "list and the settings are one column beside the pages, left or "
                                                    "right: the arrow in its head moves it, its edge drags it wider, "
                                                    "and it keeps both. The gear opens the detection parameters a "
                                                    "profile decides, for the case where none of the three is close "
                                                    "enough. A change of the detection is not run at once: the pairs "
                                                    "of the last run are kept and the panel says they are out of "
                                                    "date until \u27f3 is pressed. The panel also says what the two "
                                                    "pages on screen are to each other, so a page the detection did "
                                                    "not pair cannot pass for a page with nothing to show. The two "
                                                    "pages are laid over each other on their artwork before they are "
                                                    "compared, and the places that still differ are boxed in red. "
                                                    "<b>Sensitivity</b> says how faint a difference still counts, "
                                                    "and <b>Most</b> how many of the loudest places are marked.")),
                              gesture(GuideText::tr("results table"),
                                      GuideText::tr("<b>The pairs that were found</b><br/>Every accepted pair is a "
                                                    "row in the side panel, numbered from 1: one page of the left book "
                                                    "and one of the right, with how different they are. A page that is "
                                                    "close to several pages of the other book is a row with each of "
                                                    "them, so two pages against three are six rows. Clicking a row "
                                                    "moves both panes to that pair; the back arrow above the table "
                                                    "takes them to the page you were reading. Turning a page by hand "
                                                    "clears the chosen row.")),
                              gesture(GuideText::tr("results table > column titles"),
                                      GuideText::tr("<b>Sort the pairs</b><br/>The list starts in the reading "
                                                    "order of the left book, from its first page. Clicking the title "
                                                    "of a column puts the list in that order, and clicking it again "
                                                    "reverses it: the difference starts at the pairs that differ "
                                                    "most, the page columns at the first page, so a click on the "
                                                    "left page title comes back to the reading order. The number of a "
                                                    "pair is not an order: its own title does nothing, and the "
                                                    "numbers stay with their pairs however the list is sorted, so "
                                                    "the pair the list called 5 is still 5.")),
                              gesture(GuideText::tr("panel > 1-3 / 4-6 / 7-9"),
                                      GuideText::tr("<b>Mark pages to delete or keep, and whole comics to keep</b><br/>"
                                                    "The bottom row \"1\" / \"2\" / \"3\" marks the left page, the "
                                                    "right page or both for deletion. The middle row \"4\" / \"5\" / "
                                                    "\"6\" marks the left page, the right page or both to keep. "
                                                    "The top row \"7\" / \"8\" / \"9\" keeps the whole left book, "
                                                    "the whole right book or both books and clears their deletion "
                                                    "marks. The page keys act on the row selected in the results table; "
                                                    "with no row selected they act on the pages on screen. Every key is "
                                                    "a toggle: pressing it again clears that mark, and a deleted page "
                                                    "turns into a kept page when a keep key is pressed. One undo step "
                                                    "takes back a whole press, including a whole-book press. A kept "
                                                    "page is listed with a check and a deleted one with a cross.")),
                              gesture(GuideText::tr("panel > \u2191 / \u2193"),
                                      GuideText::tr("<b>Walk the results</b><br/>Up and Down choose the previous and "
                                                    "next pair of the results and move both panes to it. With no row "
                                                    "chosen, Down takes the first pair and Up the last; the ends do "
                                                    "not wrap. While the panel has pairs, it keeps these two keys; "
                                                    "without a run they scroll the page as usual.")),
                              gesture(GuideText::tr("library > two comics > Compare two comics"),
                                      GuideText::tr("<b>Compare two comics from the library</b><br/>Select exactly "
                                                    "two comics in a folder, a list or the unified page and choose the "
                                                    "entry from the context menu: the reader opens them side by side, "
                                                    "linked. Unless the comparison settings turned it off, the "
                                                    "duplicate-page detection then runs on its own, the panel shows "
                                                    "its progress while the pages can still be read, and the panes "
                                                    "land on the first pair it found. A pair that was analysed "
                                                    "before is not run again: it goes straight to its first pair. The "
                                                    "cancel button of the panel skips the run for this comparison "
                                                    "only. The two comics may come from different libraries, and the "
                                                    "back button of the results returns each side to the page its "
                                                    "comic was last read at.")),
                              gesture(GuideText::tr("panel > \u21b6 / \u21b7"),
                                      GuideText::tr("<b>Undo and redo a mark or a row move</b><br/>Walks the marks and "
                                                    "the preview row moves back and forward, one step at a time: the pages "
                                                    "one click marked, or the pages it kept, or one moved row. Marks and "
                                                    "the merged order live while the application runs: closing the "
                                                    "comparison and opening the same pair again in the same run keeps "
                                                    "them, while a full restart starts clean.")),
                              gesture(GuideText::tr("panel > Merge preview"),
                                      GuideText::tr("<b>Arrange the merged pages</b><br/>The Merge preview tab "
                                                    "beside Pairs is the export plan and is independent of the "
                                                    "duplicate analysis. By default the two books interleave by source "
                                                    "page number with the left page first. Drag a row by its handle "
                                                    "or body, dropping on a row edge or the empty area below the last "
                                                    "row, or use its more menu to move it up, down, to the top or to "
                                                    "the bottom; impossible moves are disabled and the moved page "
                                                    "stays selected and visible. The reset button restores the "
                                                    "default for the current left pane. Left rows read merged number, keep mark, "
                                                    "delete mark, thumbnail and source page; right rows read merged "
                                                    "number, keep mark, delete mark, source page and thumbnail, so "
                                                    "both marks sit together right after the merged number and "
                                                    "only the final outer column differs. The two marks are "
                                                    "different toggle icons: a green filled check lights when a "
                                                    "page is kept, a red filled cross lights when it is deleted, "
                                                    "and each is a dim neutral outline when off; an active mark "
                                                    "stays bright even when the rest of its excluded row is "
                                                    "faded. Merged and source page numbers stay fully readable on "
                                                    "excluded and selected rows and widen with the font. The reset "
                                                    "and settings buttons and the row grip and more button are "
                                                    "quiet rounded vector icons with clear hover and disabled "
                                                    "states; the grip and more button stay at the row ends in a "
                                                    "narrow panel, the thumbnail shrinks first and page numbers "
                                                    "keep their digits. The preview settings choose the column "
                                                    "order for each side and the thumbnail size. Clicking an icon "
                                                    "marks or clears that page and its tooltip names the action. "
                                                    "The same preview and marks appear in the export dialog.")),
                              gesture(GuideText::tr("panel > Export marked pages"),
                                      GuideText::tr("<b>Export the marked pages</b><br/>The dialog chooses one merged "
                                                    "archive or two separate archives, and either only the pages marked "
                                                    "to keep or every page not marked for deletion. A merged archive "
                                                    "follows the order shown in the Merge preview and numbers its "
                                                    "pages with enough digits for the exported count, at least two "
                                                    "digits. Separate archives keep each comic's page order, source "
                                                    "page names and skip a side with no selected page; a page without "
                                                    "a source name (for example a PDF page) is numbered the same way. "
                                                    "In separate layout the merged order cannot be dragged. The "
                                                    "dialog shows one settings tab for a merged archive and two "
                                                    "tabs, left and right, for separate archives; each archive has its "
                                                    "own saved folder and file name, three independent sets kept for "
                                                    "the next export. The file name field wraps long names over at "
                                                    "least three lines and stays one legal name; under it the new-file "
                                                    "preview shows the marker, folder, name stem and extension on "
                                                    "separate selectable lines. The pages are copied as they are, an existing "
                                                    "file is never replaced, and the dialog can delete the originals "
                                                    "only after every archive was written and read back. The button "
                                                    "under the export tile opens the export folder, even before there "
                                                    "is a file, and asks which folder to open when the two comics are "
                                                    "apart.")),
                      } });

    sections.append({ GuideText::tr("Bookmarks"),
                      {
                              action({ SET_BOOKMARK_ACTION_Y },
                                     GuideText::tr("<b>Set or remove a bookmark</b><br/>Marks the page that is on screen.")),
                              action({ SHOW_BOOKMARKS_ACTION_Y },
                                     GuideText::tr("<b>Show the bookmarks</b><br/>Pick one to jump to it.")),
                      } });

    sections.append({ GuideText::tr("Magnifying glass"),
                      {
                              action({ SHOW_MAGNIFYING_GLASS_ACTION_Y },
                                     GuideText::tr("<b>Show or hide the magnifying glass</b><br/>It follows the mouse "
                                                   "over the page.")),
                              action({ SIZE_UP_MGLASS_ACTION_Y, SIZE_DOWN_MGLASS_ACTION_Y },
                                     GuideText::tr("<b>Resize the glass</b><br/>Changes the size of the glass, not what "
                                                   "it shows.")),
                              action({ ZOOM_IN_MGLASS_ACTION_Y, ZOOM_OUT_MGLASS_ACTION_Y },
                                     GuideText::tr("<b>Zoom inside the glass</b><br/>Changes what the glass shows, not "
                                                   "its size.")),
                              action({ RESET_MGLASS_ACTION_Y },
                                     GuideText::tr("<b>Reset the magnifying glass</b><br/>Back to the default size and "
                                                   "zoom.")),
                              gesture(GuideText::tr("Alt / Ctrl / Shift + wheel"),
                                      GuideText::tr("<b>Resize the glass with the wheel</b><br/>Alt changes the width, "
                                                    "Ctrl the height and Shift the zoom inside the glass; the plain wheel "
                                                    "changes its size.")),
                      } });

    sections.append({ GuideText::tr("Tools"),
                      {
                              action({ SHOW_DICTIONARY_ACTION_Y },
                                     GuideText::tr("<b>Dictionary and translator</b><br/>Select text on the page and "
                                                   "look it up.")),
                              action({ SHOW_FLOW_ACTION_Y },
                                     GuideText::tr("<b>Page flow</b><br/>Browse the pages visually; the wheel moves and "
                                                   "Enter opens the page under the cursor.")),
                              action({ PANEL_PAGE_ACTION_Y, PANEL_CUT_ACTION_Y, PANEL_VIEW_ACTION_Y,
                                       PANEL_HISTORY_ACTION_Y, PANEL_SETTINGS_ACTION_Y },
                                     GuideText::tr("<b>Show or hide a block of the tool window</b><br/>Page, Cut, View, "
                                                   "History and Settings each have an entry in View → Panels and a key. A "
                                                   "block dragged out of the window becomes a window of its own; drop it "
                                                   "on another tool window to join it back, and press Esc to put the "
                                                   "gesture down.")),
                              action({ RESET_PANEL_LAYOUT_ACTION_Y },
                                     GuideText::tr("<b>Reset panel layout</b><br/>Puts every torn-off block back where it "
                                                   "started, unfolds it and gives the tool window its default place.")),
                              action({ OCR_CAPTURE_ACTION_Y },
                                     GuideText::tr("<b>Capture image (OCR)</b><br/>Mark the text on the page, adjust the "
                                                   "rectangle, read it, and copy, correct or save the result; the "
                                                   "selection can also be written as a PNG next to the library. "
                                                   "Captures are named by a tag template such as "
                                                   "{comic}_p{page}_{text}, and the name can also be edited by hand. "
                                                   "A thin bar under the panel shows how much of the recognition "
                                                   "is done, and each recognized line is outlined inside the "
                                                   "rectangle; shrinking it keeps the lines still inside without "
                                                   "recognizing again. A long name is fitted to the path limit by "
                                                   "shortening the comic name in the middle while keeping the "
                                                   "recognized text, unless that switch is turned off. After a save, a card names the file and offers Open "
                                                   "file and Show in folder; Enter on its default button leaves the "
                                                   "capture, and Esc, any other key or a click elsewhere closes it. "
                                                   "A switch under the buttons can end the capture after every "
                                                   "written save instead.")),
                              gesture(GuideText::tr("Page turns, %1, Esc").arg(currentKey(SAVE_ACTION_Y)),
                                      GuideText::tr("<b>Capture a run of pages</b><br/>The rectangle belongs to the page, "
                                                    "so turning pages, scrolling and zooming keep it in place; pages are "
                                                    "not recognized automatically after a turn. Saving a page that was not "
                                                    "recognized yet recognizes it first and asks before writing. A plain "
                                                    "click does nothing: the left button draws the rectangle. The panel "
                                                    "can be dragged, resized and its text enlarged.")),
                      } });

    sections.append({ GuideText::tr("Files"),
                      {
                              action({ DELETE_COMIC_ACTION_Y, PERMANENT_DELETE_COMIC_ACTION_Y },
                                     GuideText::tr("<b>Delete the comic, or delete it permanently</b><br/>The first "
                                                   "one moves it to the trash (or to the library trash). The second one "
                                                   "only works inside the Trash, where the confirmation dialog shows the "
                                                   "file location and lets you open it first. It is also how the "
                                                   "library trash is emptied.")),
                              action({ OPEN_CONTAINING_FOLDER_ACTION_Y },
                                     GuideText::tr("<b>Show in the file manager</b><br/>Opens the folder of the comic "
                                                   "with the file selected.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Locate in YACReader Library</b><br/>Brings the library "
                                                    "window to the comic's folder, selects it and sweeps a blue frame "
                                                    "over its cover. Only a comic opened from a library has a folder "
                                                    "to show; the library is started when it is not running.")),
                              action({ SAVE_IMAGE_ACTION_Y, EXTRACT_PAGES_ACTION_Y },
                                     GuideText::tr("<b>Save or extract the pages</b><br/>The first one writes the page on "
                                                   "screen as an image; the second one writes the pages as they are "
                                                   "stored in the comic. Neither has a key by default.")),
                              action({ MARK_MODE_ACTION_Y, MARK_IN_ACTION_Y, MARK_OUT_ACTION_Y, MARK_PAGE_ACTION_Y, SAVE_ACTION_Y, PREVIEW_CUT_ACTION_Y,
                                       CUT_PREV_SEGMENT_ACTION_Y, CUT_NEXT_SEGMENT_ACTION_Y, CUT_SEGMENT_START_ACTION_Y, CUT_SEGMENT_END_ACTION_Y,
                                       CUT_SPLIT_ROW_ACTION_Y, CUT_UNDO_ACTION_Y, CUT_REDO_ACTION_Y },
                                     GuideText::tr("<b>Cut pages into a new file</b><br/>The first key opens cut "
                                                   "mode and its page rail: the page flow's strip, turned vertical, "
                                                   "with the in/out ranges and the pages marked for removal picked "
                                                   "out on it in the two colours of the cut marks. The in and out "
                                                   "point keys (or Ctrl+Up and Ctrl+Down, which "
                                                   "leave the bare arrows scrolling the page) start and end a range "
                                                   "to keep; a second range starts with the next in point. The remove "
                                                   "key marks the page on screen, and the same key takes the mark "
                                                   "back; the mode shows one page at a time, so entering it turns "
                                                   "double page and joined spreads off for as long as it lasts and "
                                                   "puts them back when it ends. Beside the page, the list of cut "
                                                   "segments shows every mark in reading order: the in/out ranges, "
                                                   "and one row per run of pages marked for removal (pages 7, 8 and "
                                                   "9 are one row), each with its page numbers and its length and a "
                                                   "number that counts its own kind, in the colour of the ranges to "
                                                   "keep or of the runs to remove. Click "
                                                   "a row to jump to its first page; the row of the page on screen "
                                                   "is the current one, the two segment keys walk the list and the "
                                                   "two end keys go to the start and the end of the current segment. "
                                                   "Ctrl-click adds one row to the choice or takes it back and "
                                                   "Shift-click takes the run from the last click, and neither of "
                                                   "them turns the page, so several non-adjacent rows can be "
                                                   "chosen, checked against the page and removed together; the "
                                                   "Remove tile names how many it would remove, and that removal is "
                                                   "one step, so one undo brings all of it back. Above the rows, "
                                                   "a line names the rule this book was last previewed or saved "
                                                   "with and how many pages that rule keeps, so the counts can be "
                                                   "read against the answer the save will use; the preview and "
                                                   "the save still ask every time. The divider between the page "
                                                   "and the list resizes the column and the width is remembered. "
                                                   "The in and out points, the split of the current range and the "
                                                   "removal of the chosen rows (or of the current row when nothing "
                                                   "is chosen) are the four tiles at the top of the "
                                                   "list; the split tile carries its own key, which cuts the range at "
                                                   "the page on screen and makes that page the first of the second "
                                                   "half, while the first page of a segment cannot be split. A row's "
                                                   "minus removes it too, and a "
                                                   "right-click on a row offers the same actions for that row. The "
                                                   "two history keys walk the plan one edit back or forward, and the "
                                                   "same two steps sit above the segment list and in the rail's gear "
                                                   "menu; the History list at the bottom of the panel opens on a "
                                                   "click and jumps straight to any step, and an edit made after "
                                                   "walking back drops the steps that were ahead. Both colours are "
                                                   "chosen in the reader's options, under Appearance, or from the "
                                                   "rail's gear menu, and the rail, the list and the minus follow "
                                                   "them at once. The "
                                                   "list is a view of the same plan: "
                                                   "nothing is reordered and no page is duplicated. A webtoon "
                                                   "browsed as sliced pages can be cut the same way: the marks "
                                                   "land on the virtual pages, the processing mode is left and "
                                                   "slicing stays on, and the copy is a new comic of PNG pages, one "
                                                   "for each slice kept, which is never compared page by page with "
                                                   "the original. The save key writes a new comic, "
                                                   "with a progress bar that can stop it, and asks which rule to apply: "
                                                   "keep the in/out ranges only, keep the ranges and subtract the "
                                                   "removal marks, or remove the marked pages only. Choosing to keep "
                                                   "both files and compare opens the comparison window as soon as the "
                                                   "copy is written; otherwise a report names the new file, its page "
                                                   "count and its folder, and offers to open it, to show it in the "
                                                   "file manager or to compare it with the original. The marks are "
                                                   "drawn only while cut mode is on, so a comic that is being read "
                                                   "shows its pages as they are; the minus can be dragged "
                                                   "anywhere in the window, onto the margin so it covers no "
                                                   "drawing, and its corner dragged to resize it, and the reader "
                                                   "keeps that place and size. The marks stay and cut mode stays on, so another rule "
                                                   "can be saved as another copy; a checkbox in the save panel "
                                                   "decides whether the save leaves cut mode instead. The panel also "
                                                   "lists the copies already saved from this book, with the rule that "
                                                   "made each, and opens the comparison window on one of them, or on a "
                                                   "file chosen by hand: it is two columns, each the vertical page "
                                                   "rail and the full page, walked as one, with a placeholder that "
                                                   "gives the number of pages where the copy has none, and a word on "
                                                   "every pair saying whether it is identical to the original byte "
                                                   "for byte. The two page rails are aligned step by step, so a page "
                                                   "the copy lacks keeps its cell there, drawn as a crossed circle; "
                                                   "the original file is only read, never changed, and the "
                                                   "plan is kept with the file, in the library database, so a comic "
                                                   "that is replaced keeps its marks. The copy is always a zip: a "
                                                   ".cbz or .zip book keeps its extension, and a RAR, 7z, tar or ARJ "
                                                   "book is repacked as a .cbz, because those containers have no "
                                                   "writer; the pages are copied byte for byte, so nothing is "
                                                   "re-encoded. The save dialog shows this above the name, in a note "
                                                   "that folds away. A folder comic, a PDF and an EPUB cannot be "
                                                   "written yet, and the dialog says so and keeps its save button "
                                                   "off. The preview browses the plan without writing anything: the "
                                                   "Preview button of the page rail leaves cut mode and asks which "
                                                   "rule to browse with, and the preview key does the same from "
                                                   "the keyboard. It asks every time, defaulting to the rule this "
                                                   "book was last previewed or saved with, so each book keeps its "
                                                   "own answer. The three rules are show the in/out ranges only, "
                                                   "subtract the pages marked for removal, or show everything "
                                                   "except those pages. The bottom page flow keeps every page; "
                                                   "only previous and next skip the pages the rule hides, and "
                                                   "the continuous strip skips them too. The panel over the page "
                                                   "stays open, can be dragged out of the drawing, and switches "
                                                   "the rule, saves the copy or ends the preview.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Saved copies and the copy's record</b><br/>The page menu "
                                                    "also has Saved copies, which opens the save panel without "
                                                    "entering cut mode: it lists the copies saved from this book and "
                                                    "compares one with the original. The comparison counts the whole "
                                                    "walk: how many pairs are identical, how many sit in the same "
                                                    "place with other content, and how many pages the copy lacks, "
                                                    "with a button for the first difference and one for the first "
                                                    "missing page; scrolling either page rail moves both sides to the "
                                                    "same pair. A copy of a book the library knows can take its "
                                                    "metadata, tags, type and rating, and optionally its reading "
                                                    "lists; reading progress, bookmarks and the read state stay with "
                                                    "the original. The after-save choice is remembered, except moving "
                                                    "the original to the trash.")),
                      } });

    sections.append({ GuideText::tr("Webtoons"),
                      {
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Convert a webtoon into pages</b><br/>A switch in the options "
                                                    "dialog. When it is on, a comic recognised as a webtoon is turned "
                                                    "into pages drawing by drawing: the page ends where the artwork "
                                                    "has a blank band, so the pages are not all the same height and a "
                                                    "long blank or black gap does not get a page of its own.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Slice the page on screen while the book is measured</b>"
                                                    "<br/>A page whose formal cut has not been made yet is shown cut "
                                                    "from its own window, together with a few pages below it, "
                                                    "while the rest of the book is measured. That cut is a look, "
                                                    "not the final page: it is never saved and the line editor "
                                                    "waits until the formal cut takes over. <i>Slice ahead while "
                                                    "measuring</i> in the panel's gear chooses how many pages ahead "
                                                    "are shown (0 keeps the whole page until its cut is final).")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Join the end of a page with the next one</b><br/>When the "
                                                    "bottom of one file page and the top of the next one are two halves "
                                                    "of one drawing, they are shown as one page, the way the two halves "
                                                    "of a page-manga spread are joined. The join is never guessed from "
                                                    "the page numbers: the artwork has to continue across the seam and "
                                                    "the two files have to be the same width.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Every page carries a picture</b><br/>A page whose rows are "
                                                    "empty, paper or one light fill apart from the lines of its "
                                                    "balloons is not a picture: it joins the nearest page that has "
                                                    "one, however tall it is, so a page of nothing but dialogue is "
                                                    "not shown. The distance is the blank between the two, then the "
                                                    "smaller drawing, then the page below, so a line of narration or "
                                                    "a sound effect is read with the picture it belongs to. A "
                                                    "drawing that is merely bright keeps its page, and the first and "
                                                    "last page of a chapter keep theirs.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>A white gutter between two pictures is a page break</b><br/>"
                                                    "A run of paper (three bands of the measurement, 48 stored rows) "
                                                    "with a picture on each side ends the page even when the page "
                                                    "would have fitted, so two panels drawn close together are read "
                                                    "apart. The page may be short. The cut never lands on a line of "
                                                    "text, and a white with no picture on one side stays inside the "
                                                    "page: it is the margin of a balloon, not a boundary.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Smallest drawing</b><br/>In the tuning and the options "
                                                    "dialog: a drawing "
                                                    "flatter than this (its height divided by its width, without the "
                                                    "empty bands around it) is folded into the page next to it "
                                                    "instead of getting a page of its own, which is how the edge of a "
                                                    "panel or a lone speech balloon stops taking a page turn. A "
                                                    "drawing also folds when both drawings beside it are more than "
                                                    "two and a half times its height, so a line of dialogue between "
                                                    "two big panels reads with them instead of taking a page turn of "
                                                    "its own. A speech balloon or a burst of speed lines around one "
                                                    "is a dialogue frame: it folds into the picture beside it "
                                                    "whatever its height. A frame that is mostly paper and ink "
                                                    "together is dialogue "
                                                    "too, which is how a burst drawn in black over a white balloon "
                                                    "is read. The nearer drawing takes it, then the smaller page, then "
                                                    "the next one; 0 turns both away.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Dialogue as a page break</b><br/>In a page much taller than it "
                                                    "is wide (at least twice the width), a caption bar or a burst that "
                                                    "touches the pictures above and below it can separate the page. "
                                                    "The frame stays whole and on the side whose picture is smaller; "
                                                    "when the two are the same height it stays on the lower page, and "
                                                    "the cut falls just outside it. A short line of dialogue never "
                                                    "separates anything.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Empty band colours</b><br/>In the View menu, the right-click "
                                                    "menu and the floating panel: lists the colours of the bands that "
                                                    "carry no artwork (white paper, a black scene break, a tint), with "
                                                    "the pages they come from; clicking a page number shows that page. "
                                                    "Every empty band is compressed by default; unticking a colour "
                                                    "keeps the bands of that colour on the page, which is the "
                                                    "exception for a book whose black or tinted bands are part of the "
                                                    "design.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Empty band drift</b><br/>Tuning (the gear of the floating "
                                                    "panel) and the options dialog: how much the brightness of a band "
                                                    "may change from one end to the other and still count as empty. "
                                                    "3 is the recommended value: the paper of a scan drifts a few "
                                                    "levels and still reads as blank, while a slow gradient is a "
                                                    "picture and never becomes a cut point. 0 accepts only a "
                                                    "perfectly even band and finds almost nothing on a scan. A band "
                                                    "that drifts yet stays one neutral tone, like the white fog of a "
                                                    "scan or a soft black edge, is blank as well: the larger share of "
                                                    "paper or ink is what decides, so a band split between black and "
                                                    "white stays a picture. A band that drifts through the whole of "
                                                    "itself is the shadow on a drawing, not a break: it is blank only "
                                                    "when one end is flat long enough to hold a page edge, or when it "
                                                    "is long enough that a page could not skip it. A page left longer "
                                                    "than the aspect "
                                                    "limit is measured again with a wider tolerance, but only bands "
                                                    "that are paper or ink are accepted there: a scanned gutter is "
                                                    "found without cutting through a coloured sky.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Empty band margin</b><br/>Tuning and the options dialog: how "
                                                    "much blank a compressed band keeps around a drawing. <i>A fixed "
                                                    "margin</i> is the recommended rule, five stored pixels on each "
                                                    "side of every blank band, so a page turn and a blank inside a "
                                                    "page show the same hairline. <i>A share of the page</i> follows "
                                                    "the width of the book instead. Only the blank around a drawing "
                                                    "is kept: the rest of the band is dropped.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Page aspect limit</b><br/>Tuning and the options dialog: a "
                                                    "page taller than this many times its width (2.0 by default) is "
                                                    "cut where the picture is not. A page is read as four layers "
                                                    "drawn on top of each other - the paper, the picture, the "
                                                    "balloons and the words - and a row is judged by the most "
                                                    "expensive layer that covers it, never by the first one found: "
                                                    "the white inside a balloon is not paper even when it is the "
                                                    "same colour, and a white garment inside a drawing is not a "
                                                    "blank. Every row is then priced, and the page ends at the "
                                                    "cheapest row; among rows of one price the page fills up to the "
                                                    "height the limit asks for first, and only takes a row past it "
                                                    "when none before it is free. The height that counts is the one "
                                                    "the reader is shown: the middle of a blank that is compressed "
                                                    "is not part of it, so a page of white is not cut for being tall "
                                                    "on disk, and a page of drawings and bands is cut even when its "
                                                    "rows of ink fit. A measured blank and the page's own paper "
                                                    "are the cheapest; the padding a balloon owns comes next, then "
                                                    "the inside of a balloon and the border where one picture ends "
                                                    "and the next begins; a row of a drawing is never used. Row for "
                                                    "row, so a seam between two panels only a few rows tall is "
                                                    "found. Where the cut goes inside a blank is the placement: "
                                                    "between two balloons, two lines of one frame included, it goes "
                                                    "in the middle of the white; beside one balloon it keeps that "
                                                    "balloon's padding; between two drawings it drops the blank "
                                                    "whole. What each page shows at its edge is the margin the "
                                                    "reader configured, so the middle of a compressed blank is shown "
                                                    "by neither page. A measured blank beats a balloon's frame: a "
                                                    "frame the detector grew over a whole blank is ignored, so a "
                                                    "caption whose frame leaked into the white above it no longer "
                                                    "hides the page boundary. A frame is not the outline of a "
                                                    "balloon: the detector grows it over the drawing whenever the "
                                                    "white around the words is wide, so a frame edge is not a "
                                                    "page edge on its own. When the rows outside the frame are "
                                                    "the drawing, the page ends at the top of the white nearest "
                                                    "the words instead, even when that row is inside the frame; "
                                                    "the picture above then stays whole. The frame edge is only "
                                                    "used when the row under it is blank. The margin is never "
                                                    "taken from a drawing: a caption that touches the artwork is "
                                                    "cut on its own outline, and when even that row is drawn, the "
                                                    "block ends at its measured blank instead. A page with no "
                                                    "cheap row at all stays as tall as it is: a continuous "
                                                    "drawing is a page, not a guillotine. A page over the limit "
                                                    "may end in a balloon's white when nothing cheaper exists, and "
                                                    "never inside a line of words. Before such a page is left "
                                                    "long it is checked once more for a narrow band of one flat "
                                                    "dark tone - the black seam an export leaves between two "
                                                    "pictures of a dark page, or between two balloons - and cut in "
                                                    "the middle of that band when the pictures on both sides are "
                                                    "worth a page and the edges above and below it do not belong "
                                                    "to one drawing. 0 keeps every page whole.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Text is never cut</b><br/>There is no switch for it: the "
                                                    "measurement finds the lines of text on every page, dark letters "
                                                    "on a light balloon and light letters on a black frame alike, and "
                                                    "a cut never crosses one. A line is the unit, not a letter, so a "
                                                    "long line of large dialogue whose characters touch is found as "
                                                    "one line instead of being taken for a drawing. A small guard "
                                                    "around each line is protected too, so the halo of a downscaled "
                                                    "glyph is not shaved. The balloon around the letters is kept as "
                                                    "well: its outline is found even when its fill is the same white "
                                                    "as the page, or when the balloon runs off the edge of the page. "
                                                    "Its frame may be cut - the white above the first line and "
                                                    "below the last one belong to the balloon, not to the "
                                                    "picture - but the letters never are: a cut near them keeps "
                                                    "the padding between the last line and the drawing, inside "
                                                    "the frame when the frame leaked into the drawing, and the "
                                                    "page edge itself shows "
                                                    "the margin the reader configured. A cut after a blank keeps "
                                                    "the same padding above the balloon, so the frame is not flush "
                                                    "with the top edge either. A blank narrower than that padding "
                                                    "is still a place the page may end: the cut goes to its far "
                                                    "edge, so the outline keeps as much room as the blank allows, "
                                                    "and between two balloons the middle of the white is used "
                                                    "however narrow it is. A page that carries nothing but "
                                                    "text is folded into the picture beside it, except at the "
                                                    "beginning or the end of a chapter, where it keeps its page.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>A page is cut once and stays cut</b><br/>The cut of a page "
                                                    "depends on the page above it and the page below it, and on "
                                                    "nothing else. A page is published only when all three are "
                                                    "measured and the two seams are known: until then it is shown "
                                                    "whole, as the file stores it, and the panel says so. A "
                                                    "provisional cut is never shown, because a page the reader has "
                                                    "seen must not change. Once published it is frozen; finishing "
                                                    "the measurement does not re-cut it. The one exception is a seam "
                                                    "that turns out to join two files after the page was shown: the "
                                                    "run is then cut again once from its first page, and "
                                                    "<i>Re-cut a run when two files join</i> in the panel can turn "
                                                    "that off.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>The page on screen is measured first</b><br/>The "
                                                    "measurement runs on three workers: the page on screen and its "
                                                    "two neighbours, the window ahead of the reader, and the rest of "
                                                    "the book, in that order. Turning a page does not interrupt the "
                                                    "rest of the book, and the rest of the book does not delay the "
                                                    "page on screen. A jump asks for the pages around the one asked "
                                                    "for first; the page itself stays whole until they are measured, "
                                                    "and the part that was skipped fills in later, in the "
                                                    "background.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Cut by the drawing, not by a setting</b><br/>A page ends at "
                                                    "a measured blank band of one tone, a paper or ink gutter "
                                                    "between two pictures, a drifting band the scan hid, a dialogue "
                                                    "frame, or a line across the whole width where two pictures "
                                                    "meet. A file seam the join rules stitched into one drawing is "
                                                    "not a cut: restoring it would chop through the picture. A page "
                                                    "that fits the limit keeps one continuous picture whole, and "
                                                    "when there is no boundary at all the page stays as tall as its "
                                                    "drawing is, so a figure, a floor or a wall is never cut in half "
                                                    "for being long. Only a page already past the limit may end at "
                                                    "the blank the drawing continues across. The empty band between "
                                                    "two drawings is still compressed away, so the page does not "
                                                    "carry a block of white in the middle.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Webtoon tools</b><br/>In the View menu: the tool window "
                                                    "over the page, shown while a converted webtoon is open. Every "
                                                    "tool the page offers is on one flat surface, one row per kind of "
                                                    "action: a step and <i>Go to…</i>, the orientation buttons, "
                                                    "<i>Join above</i> / <i>Join below</i> / <i>Cancel the join</i>, "
                                                    "<i>Manual cut</i> / <i>Whole page</i> / <i>Preview</i> (and "
                                                    "<i>Restore</i> when the page hides rows), the <i>Original</i> / "
                                                    "<i>Sliced</i> switch with <i>Undo</i> and <i>Redo</i>, and the "
                                                    "step list when there is more than the page you opened. A tool "
                                                    "that has a key prints it under its name, on the same tile: the "
                                                    "manual cut, undo and redo, the save key (on the button it will "
                                                    "run) and the delete key of a selected line. Nothing "
                                                    "folds: an action the page cannot take is simply not shown, so "
                                                    "the window is as tall as its rows. While the manual cut is open "
                                                    "the browsing rows give way to <i>Save and stay</i>, <i>Save and "
                                                    "exit</i> and <i>Discard changes and exit</i>. The gear opens "
                                                    "the measurement and the storage, the empty band colours, the "
                                                    "fade and the help; leave them alone unless a book cuts badly, or "
                                                    "press <i>Restore the recommended values</i> after a developer has "
                                                    "changed one. Drag the window by its title, hide it with the ×, "
                                                    "and tick <i>Fade</i> to let it step back while you read; Tab "
                                                    "moves through its controls and Esc returns to the page. The "
                                                    "measurement is printed above the rows, so it does not scroll "
                                                    "away. While a long book is measured the window says <i>Measuring "
                                                    "the cuts…</i> and, under the counts, how many seams are left, "
                                                    "how fast they are being measured and about how long is left, or "
                                                    "that the sweep has stopped moving; the page is readable and the "
                                                    "page count becomes exact when it ends. <i>Pause while I work</i> "
                                                    "in the settings stops the walk over the rest of the book until "
                                                    "it is unticked, and the manual cut pauses it by itself; the page "
                                                    "on screen and its neighbours are measured either way. Its place "
                                                    "is kept relative to "
                                                    "the reader window, so a book closed and reopened, or a window of "
                                                    "another size, puts it back in the same corner; <i>Reset panel "
                                                    "position and size</i> in the settings brings back the top-right "
                                                    "place.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Blank bands</b><br/>Tuning and the options dialog: "
                                                    "<i>Compress the empty bands</i> (the recommended value) drops "
                                                    "the blank rows and keeps five stored pixels on each side of each "
                                                    "drawing, so the padding of an export does not push a joined "
                                                    "drawing apart and a page turn shows the same hairline. The margin "
                                                    "is kept even when the cut itself falls in the middle of a blank: "
                                                    "the rest of that band is dropped, so the two pages do not show it "
                                                    "twice. A band that is not one tone stays, and the rows of a line "
                                                    "of text are never dropped. Neither is a run of paper the "
                                                    "measurement did not call an empty band when it is shorter than "
                                                    "twice the padding a balloon keeps around its words: that is "
                                                    "the white inside a balloon whose lines the detector missed, "
                                                    "and dropping it would cut the balloon into a strip of its "
                                                    "outline. <i>Keep the empty bands</i> shows them "
                                                    "and cuts through their middle, so each page keeps one half.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Join above, join below, cancel the join</b><br/>The two join "
                                                    "verbs put the page on screen together with the one above or the one "
                                                    "below, whether the boundary was cut by the machine, folded by it, "
                                                    "split by a line you drew, or taken apart a moment ago. One "
                                                    "<i>Cancel the join</i> entry takes a joined page apart again, "
                                                    "whatever made the join; the machine's own answer is kept and the "
                                                    "same two buttons put it back. A page the machine left whole was "
                                                    "not joined and gets no way back: open <i>Manual cut</i> and draw "
                                                    "the line yourself.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Orientation of a page</b><br/>The View menu and the "
                                                    "right-click menu turn the page on screen with <i>Rotate this "
                                                    "page</i>; the webtoon window's Turn group flips it horizontally or "
                                                    "vertically, turns it 90 degrees either way, turns it upside down, "
                                                    "or puts it back upright. The buttons compose on the page on "
                                                    "screen, so a flip reverses an existing turn and two flips cancel. "
                                                    "The turn belongs to the page and comes back with the book; a "
                                                    "spread is turned as one picture. A webtoon slice keeps its own "
                                                    "mark with the cut.")),
                              action({ OCR_NOTE_ACTION_Y },
                                     GuideText::tr("<b>Dialogue of a turned page</b><br/>When a page is turned — "
                                                   "a page manga, a spread, a whole webtoon page or a slice — the "
                                                   "reader recognises its text from the upright page and writes it in "
                                                   "a card above the drawing, in the gap between the page and the "
                                                   "top of the reader. The card appears as soon as the page is turned: "
                                                   "its header names the page or slice and the turn, the words follow, "
                                                   "and a progress row says how many tiles are done and how long is "
                                                   "left. A page with no words keeps the card and says so. The card is "
                                                   "laid out beside a visible tool window, never under its controls. "
                                                   "A gap too short for the card puts it just below the top edge, over "
                                                   "the page's upper edge. Drag the card to keep another place — it "
                                                   "stays in the same relative spot when the window changes — or "
                                                   "double-click it to return it to the gap; Esc puts it away for "
                                                   "the page on screen. The words can be selected, corrected and "
                                                   "copied, and <i>Recognize again</i> drops the answer kept for the "
                                                   "unit and reads it once more. The manual cut, the mark mode, the "
                                                   "original page, the whole-page strip, capture mode and a "
                                                   "comparison hide it. <i>Note on a turned page</i> in the View "
                                                   "menu turns the automatic recognition off and on.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Automatic recognition</b><br/>The reader recognises a webtoon "
                                                    "when the comic opens, whether or not the conversion is on, and "
                                                    "never joins its pages into spreads.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Why a book is slow</b><br/>The panel above the tools explains a "
                                                    "wait from what was detected: the first measurement (every page is "
                                                    "decoded once to find its cuts, and the result is saved), a resumed "
                                                    "measurement (only the missing pages), or a solid archive (reading or "
                                                    "jumping to a later page unpacks the pages before it first). A solid "
                                                    "archive is named only when the archive reader reported it so, and a "
                                                    "finished book hides the explanation. When the panel is hidden, the "
                                                    "loading message in the middle carries the same reason.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Measure this comic again</b><br/>In the menu: forgets the stored "
                                                    "measurement, keeps your marks and scans the comic again.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Where the cut data is kept</b><br/>The gear of the floating "
                                                    "panel, under <i>Webtoon cut data</i>. By default the cuts of a converted "
                                                    "webtoon are written next to the comic as <i>book.cbz.ywc.json</i>, "
                                                    "a plain JSON file that travels with the book and that a script can "
                                                    "read; the library database can be ticked as well, and at least one "
                                                    "of the two is always kept. The file follows the work: your lines, "
                                                    "the page sizes and the seams are written while the book is still "
                                                    "being measured, and the whole cut table is added when the last page "
                                                    "is done. <i>Also store the measurement</i> puts "
                                                    "the measurement itself in the same file, so another computer opens "
                                                    "the book without measuring it again, at 6 to 15 MB per book. "
                                                    "<i>Save cut data now</i> writes it on demand, with its full path.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Export the corrections and the measurement</b><br/>The gear of "
                                                    "the floating panel: writes <i>book.cbz.ywc.dataset.json</i> next to "
                                                    "the comic. It holds one entry per file page with the empty bands the "
                                                    "machine measured, your corrections and the counts the analysis "
                                                    "reached, so the automatic cut can be tuned against what you fixed.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Processing mode</b><br/>Open a webtoon in it from the View menu, "
                                                    "or let it open by itself with <i>Open webtoons in processing mode</i> "
                                                    "in the options. The mode keeps the reader on pages, turns the "
                                                    "conversion on for this book even when its switch is off (without "
                                                    "changing the switch), and puts the view back on the way out. "
                                                    "Comparison, the page editor and OCR leave the mode, and it leaves "
                                                    "them.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Source strip</b><br/>On the left, over the page: the whole comic "
                                                    "as it was drawn, one file page under the other, scrolled to the part "
                                                    "on screen. Each file page carries its number in the slot on the "
                                                    "strip's right, with a line between one page and the next and the "
                                                    "page on screen brighter; the slot is not part of the page, so a "
                                                    "click there draws nothing. Everything except that part is dimmed, "
                                                    "so the strip says "
                                                    "where the page in the middle comes from; a drawing made of two files "
                                                    "lights both of its pages. The right edge drags to change the width, a "
                                                    "double click on it fits the strip to the page again, and the View menu "
                                                    "shows or hides it. While the manual cut is open the strip is "
                                                    "editable: dragging the top or bottom edge of the box moves that cut, "
                                                    "dragging the box moves both, and a right click on a region marks it "
                                                    "compressed or shown. Trimming the bottom edge keeps the page above "
                                                    "the line, and the rows that leave it are compressed. A top edge is "
                                                    "the boundary with the page above: dragging it up cuts that page at "
                                                    "the new row and gives the rows under it to this slice, dragging it "
                                                    "down compresses the rows above the line, and the page above does not "
                                                    "grow over them. The same edge dragged again moves the same line, never "
                                                    "a second one. The middle does not change while the edge is under the "
                                                    "pointer: it is cut again, and frozen again, once the edge is let go, "
                                                    "and each move is one step of the history. Discarding or saving the "
                                                    "session brings the strip back to the slice on screen.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Original page and sliced page</b><br/>The segmented control of "
                                                    "the panel chooses the page set the middle shows: the file pages "
                                                    "or the pages the cut made. Browsing the original pages shows "
                                                    "every file page as the reader's own continuous strip, with the "
                                                    "cut lines read-only on it. It opens on the current cut, keeps "
                                                    "its own fit and zoom, and going back to the sliced page lands on "
                                                    "the slice that shows the row in the middle. The original page "
                                                    "is also where a page the machine cut too much is put back "
                                                    "together: it shows the automatic lines and the blank bands they "
                                                    "hid.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Each view keeps its own size</b><br/>Five displays each remember "
                                                    "their own fit and zoom: ordinary page reading, the sliced pages "
                                                    "of a webtoon, its original pages, the manual cut's sliced page "
                                                    "and the manual cut's original page. Changing one — W, V, A, "
                                                    "+ / -, Ctrl+0, Ctrl+wheel — never changes another, and the fit "
                                                    "and zoom of ordinary page reading are not touched by any webtoon "
                                                    "view. Browsing the original pages and the manual cut's original "
                                                    "page both use the reader's continuous strip and both follow W, V, "
                                                    "A and the zoom keys. In the manual cut such a key never re-cuts "
                                                    "the draft: on the sliced page it rescales the frozen page and "
                                                    "keeps its rows; on the original page it changes that strip's own "
                                                    "fit or zoom. The sizes are stored: the next session, and the next "
                                                    "book, open on the ones you chose.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>The source strip and the marks</b><br/>Browsing the sliced "
                                                    "pages, click a page in the left strip to jump to its slice. The "
                                                    "strip carries the machine's lines and its grey bands on every "
                                                    "page in view, the hidden rows at a page edge included. A hidden "
                                                    "band (grey, or red for one you dropped) has no slice: clicking "
                                                    "it shows those rows for a moment, and the next turn lands on the "
                                                    "slice below it and the previous turn on the slice above it. That "
                                                    "look is not a page, a mark or a history step. Right-click a band "
                                                    "there to hide or show it and open the manual cut on it, already on "
                                                    "that choice. The machine's bands carry your badge in grey; a band "
                                                    "you drop is red with a minus. Once you decide about a band, its "
                                                    "grey reminder is not drawn any more, but the machine's table is "
                                                    "never changed: discarding the session brings the grey band back.")),
                              action({ WEBTOON_MANUAL_CUT_ACTION_Y },
                                     GuideText::tr("<b>Manual cut</b><br/>The panel button enters the manual cut "
                                                   "and switches the panel to its editing page. The middle keeps the "
                                                   "sliced page it was on, frozen, with a thin frame: a line added "
                                                   "inside it shows the regions without re-cutting the page under the "
                                                   "pointer. The session is a draft: an edit changes the layer and the "
                                                   "marks on the frozen page, and the new cut is laid out when the preview "
                                                   "or the whole page is switched, or when the manual cut is saved "
                                                   "or left. A fit or zoom key is not an edit: it lays the same frozen "
                                                   "page out at the new size and keeps its rows. The whole page and "
                                                   "the Original page keep their scroll while "
                                                   "you edit. Leaving the whole page lands the sliced page on its current "
                                                   "cut region: the slice it opened on, the one named with <i>Set as the "
                                                   "current cut region</i>, or the piece the last edge kept in view. A "
                                                   "line on the first or last row of the slice is drawn just inside "
                                                   "the frame, so a cut on the slice boundary stays visible. Click on "
                                                   "the page to add a line at that row, click a line to select it, "
                                                   "drag it to move it; the selected line gets a light or dark casing "
                                                   "and a handle at each end, so it reads on paper and on ink. "
                                                   "Right-click the page for the session's menu: the action of the "
                                                   "line under the pointer, of the region (drop or keep it) or of a "
                                                   "compressed band (show it) comes first; then <i>Save and exit</i>, "
                                                   "<i>Save and stay</i> and <i>Discard</i>; the book's file commands "
                                                   "are under <i>File</i>, the rest under <i>More</i>. A line drawn in "
                                                   "the blank a compressed band dropped, or on the first row of the "
                                                   "drawing below it, starts a page at that drawing: the blank already "
                                                   "separates them, so the line only names the boundary. A line above "
                                                   "the first drawing or below the last one has nothing to start and "
                                                   "changes no page. The bottom page flow "
                                                   "stays closed "
                                                   "while the manual cut is open. A joined slice gets one frame around "
                                                   "the whole page, and the junction of its file pages is marked by a "
                                                   "dashed line naming the page above and below. The first click after "
                                                   "the window comes back to the front only brings it forward; it does "
                                                   "not add a line. The lines stick out of the drawing "
                                                   "on both sides; "
                                                   "<i>Cut line overhang</i> in the options says how far. White is a "
                                                   "machine cut, grey is a machine cut turned off (its data stays), "
                                                   "light blue is the reader's own. Delete or Backspace removes the "
                                                   "selected line; a machine line is only turned off. A line moved "
                                                   "beside a kept or dropped region takes that region's state with it. "
                                                   "A joined page is one region: dropping or showing it acts on both "
                                                   "of its file pages. A slice that joins two files is cut band by "
                                                   "band, each line on the file page of the band it lands on; a turned "
                                                   "slice is edited on the Original page, while its sliced page stays "
                                                   "read-only, and the panel says why the middle cannot be edited.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Wheel and Up/Down while cutting</b><br/>The page being edited "
                                                    "is long, so positioning it must not take it away. Behind the "
                                                    "gear, <i>The wheel only scrolls</i> and <i>Up and Down only "
                                                    "scroll</i> are ticked by default: at the edge of the frozen page "
                                                    "the wheel keeps scrolling instead of moving to another cut, and "
                                                    "Up/Down scroll even when they are also bound to the page turn. "
                                                    "Left and Right still turn the slice. Untick a switch to give that "
                                                    "gesture its turn back.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Show the whole page</b><br/>In the manual cut, <i>Whole page</i> "
                                                    "switches the middle to a continuous strip of the book's file "
                                                    "pages, with the cut layer on it; its label turns into "
                                                    "<i>Only the current cut region</i> and takes you back to the "
                                                    "sliced page. The manual cut keeps the page set it came from: "
                                                    "started while browsing the original pages it opens this strip "
                                                    "directly, and leaving the cut on it returns to browsing the "
                                                    "original pages. The strip is the reader's own: the pages touch, "
                                                    "they read on the reader's background, and the left strip keeps "
                                                    "following the slice. It is a look, not a reading preference — it "
                                                    "opens for this session and the reader's mode and rotation are put "
                                                    "back when it closes, while its own fit and zoom are remembered. It "
                                                    "is a strip because a slice that joins two files spans both of "
                                                    "them: only a strip across the two pages shows the join and both "
                                                    "sides of it in one editable surface. It opens on the current cut, "
                                                    "fitted so that one original page is whole, and a joined slice "
                                                    "opens centred on the join. Adjusting a cut there — a line added, "
                                                    "moved or deleted, a band compressed or restored, an undo — leaves "
                                                    "the strip where it is, and scrolling never moves the slice the "
                                                    "session is on; right-click a region and choose <i>Set as the "
                                                    "current cut region</i> to move it. + / - and Ctrl+0 zoom its own "
                                                    "strip; W, V and A set its own fit and never change the reading fit "
                                                    "or zoom. Up, Down and the wheel scroll the pages continuously; "
                                                    "Left and Right jump to the previous or next original page. Every "
                                                    "page is shown upright there: a page you turned while reading "
                                                    "comes back as it was drawn, because a cut line is a row of that "
                                                    "page. In the sliced view, Left and Right turn the slice and the "
                                                    "middle follows, while Up, Down and the wheel scroll it. "
                                                    "<i>Restore hidden bands</i> brings back every band the page hides "
                                                    "or drops in one step. The instructions are in the <i>How to use "
                                                    "this mode</i> fold and can be selected and copied.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Preview the current cut</b><br/>In the manual cut, "
                                                    "<i>Preview the current cut</i> shows the sliced page with the cuts "
                                                    "the draft has drawn so far: the marks come off, the page is live, and "
                                                    "nothing is written. It opens on the current cut region and turns "
                                                    "slices like the sliced page. Its label turns into <i>Back to "
                                                    "editing</i>, and going back freezes the slice that was previewed, so "
                                                    "the new cut becomes the page you edit. It is a look, not a save: the "
                                                    "session stays a draft and the history keeps its steps. It shares the "
                                                    "cut sliced page's fit and width and is exclusive with the whole page.")),
                              action({ SAVE_ACTION_Y },
                                     GuideText::tr("<b>Save the lines</b><br/>The manual cut is a draft: the browsing page "
                                                   "does not come back until it is saved or discarded. <i>Save and stay</i> writes "
                                                   "the reader's layer and stays; <i>Save and exit</i> writes it and leaves, and "
                                                   "the whole session becomes one step of the browsing history. The save key does "
                                                   "what Options says, save and stay by default. <i>Discard changes and exit</i> "
                                                   "puts back the layer the session started from, strip edits included, and writes "
                                                   "nothing; it does not ask first, and the session's steps go with it while the "
                                                   "browsing history keeps its place. Escape asks about unsaved changes before it "
                                                   "leaves the cut; leaving the book writes it too. The panel shows unsaved "
                                                   "changes.")),
                              action({ WEBTOON_UNDO_ACTION_Y, WEBTOON_REDO_ACTION_Y },
                                     GuideText::tr("<b>Undo and redo</b><br/>One step per gesture: a line, a dropped "
                                                   "region, a split, a join, a rotation or a flip. Browsing and the manual "
                                                   "cut each have a history, in memory and listed in the panel, and Ctrl+Z / "
                                                   "Ctrl+Shift+Z (or Ctrl+Y) walk the one of the page you are on; a step can also be clicked "
                                                   "and each page has its two buttons. The last hundred steps of each are "
                                                   "kept. In the manual cut an undo leaves you on the cut you were editing "
                                                   "and only moves lines and marks: the frozen page is not re-cut or "
                                                   "re-laid out, and back at the session's first step the book is as clean "
                                                   "as it was opened. A direct edit (a keep, a drop, an edge, a box, "
                                                   "<i>Restore hidden bands</i>) keeps the frozen page too; its new cut "
                                                   "arrives when the view is switched or the session ends. Browsing undo "
                                                   "saves the restored layer at once, and "
                                                   "undoes a saved session as that one step.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>Page flow</b><br/>The strip at the bottom of the reader keeps "
                                                    "the file pages of the comic, one card each, with the real page as "
                                                    "its thumbnail. In the processing mode it reads \"File page\" and "
                                                    "shows the sliced page beside it; a card of a drawing made of two "
                                                    "files is the first of them, and choosing a card lands on the slice "
                                                    "that shows that page.")),
                              action({ GO_TO_PAGE_ACTION_Y },
                                     GuideText::tr("<b>Go to a page, or jump by a number of pages</b><br/>In the reader "
                                                   "the window opens on the page field, or on the relative jump when Options "
                                                   "says so; with <i>Remember the focused jump</i> it opens on the field you "
                                                   "used last. Type a number and press Enter to go there. Tab walks the "
                                                   "window: in the relative jump, + or Enter goes to the higher page number "
                                                   "and - to the lower one, and an empty page field on Enter does the same "
                                                   "as +. <i>Keep this window open after a jump</i> leaves it ready for the "
                                                   "next one, and the help block folds away and stays folded. In the "
                                                   "processing mode the window has a field for the page of the file and "
                                                   "one for the sliced page, opens on the unit you used last, and both "
                                                   "windows name their two direction buttons Lower page number and Higher "
                                                   "page number. The step starts at ten pages after slicing and five in "
                                                   "the normal reader; changing it in the window keeps it, and the panel's "
                                                   "step field moves by the same number.")),
                              gesture(GuideText::tr("no key"),
                                      GuideText::tr("<b>The page menu</b><br/>A right click on the page opens the "
                                                    "commands of the state you are in. Normal reading keeps the whole "
                                                    "list: file, page, cut, view, tool and option entries in the order "
                                                    "the window registers them, each with its key. A mode has its own "
                                                    "shorter list: cut mode offers the plan, its history and the "
                                                    "segment walk; a sliced webtoon starts with <i>Manual cut</i>, "
                                                    "then the joins, undo/redo, the processing surface and the page; "
                                                    "the comparison offers its verbs; capture offers the way out, the "
                                                    "note and the page turn. The book's file commands sit under "
                                                    "<i>File</i>; the tools, window and help block and a mode's rare "
                                                    "commands sit under <i>More</i>. Those are the only two submenus, "
                                                    "and neither nests. On a webtoon <i>Join above</i> / <i>Join "
                                                    "below</i> sit beside <i>Cancel the join</i>. An entry that "
                                                    "cannot run is greyed. In the manual cut the top is the action of "
                                                    "the line, region or compressed band under the pointer "
                                                    "(<i>Delete this line</i>, <i>Disable this cut</i>, <i>Mark as "
                                                    "compressed</i>, <i>Show this band</i>), then <i>Save and "
                                                    "exit</i>, <i>Save and stay</i> and <i>Discard</i>, then "
                                                    "undo/redo; page turning, the plan, the joins and the file block "
                                                    "are not on the first level. One click closes it; the tool window "
                                                    "keeps the place you gave it.")),
                      } });

    sections.append({ GuideText::tr("Settings and appearance"),
                      {
                              action({ OPTIONS_ACTION_Y },
                                     GuideText::tr("<b>Options</b><br/>Language, theme and background, page flow, image "
                                                   "adjustment, mouse and scroll behaviour, webtoon pages, and the "
                                                   "Updates group, where the daily startup check can be turned off or "
                                                   "a check run now.")),
                              gesture(GuideText::tr("Tab"),
                                      GuideText::tr("<b>Reach the toolbar from the keyboard</b><br/>Tab moves "
                                                    "the focus from the page to the tool buttons. There the arrow "
                                                    "keys move between the buttons instead of turning the page, and "
                                                    "Space or Return presses the one that has the focus.")),
                              action({ SHOW_EDIT_SHORTCUTS_ACTION_Y },
                                     GuideText::tr("<b>Edit the shortcuts</b><br/>Changes any key shown here; this page "
                                                   "follows the new keys the next time it is opened. No key by "
                                                   "default.")),
                              action({ HELP_ABOUT_ACTION_Y },
                                     GuideText::tr("<b>About, help and this guide</b><br/>The dialog this page belongs "
                                                   "to. Its Check for updates button asks the public fork release feed "
                                                   "for a newer version and opens the release page in the browser; "
                                                   "nothing is downloaded or installed.")),
                              action({ CLOSE_ACTION_Y },
                                     GuideText::tr("<b>Escape</b><br/>In the manual cut, leaves the cut and asks about "
                                                   "unsaved changes instead of closing the reader. Otherwise closes the "
                                                   "magnifying glass, the page flow or the dictionary when one of them is "
                                                   "open; if none is, it closes the window, depending on the option.")),
                      } });

    return sections;
}

QString escape(const QString &text)
{
    return text.toHtmlEscaped();
}

}

QString featureGuideHtml()
{
    QString html = QStringLiteral("<html><head><style type=\"text/css\">"
                                  "h1, h2 { color: #302f2d; font-weight: normal; }"
                                  "h1 { font-size: 20px; }"
                                  "h2 { font-size: 14px; margin-top: 14px; margin-bottom: 4px; }"
                                  "td { padding: 2px 6px 3px 0; vertical-align: top; }"
                                  "td.key { color: #C19441; font-weight: bold; }"
                                  "</style></head><body>");

    html += QStringLiteral("<h1>%1</h1><p>%2</p>")
                    .arg(escape(GuideText::tr("Feature guide")),
                         escape(GuideText::tr("Everything the reader can do, grouped by area. The keys are the ones "
                                              "in effect right now; change them in Options, Edit shortcuts, and this "
                                              "page follows.")));

    for (const Section &section : sections()) {
        html += QStringLiteral("<h2>%1</h2>").arg(escape(section.title));
        html += QStringLiteral("<table width=\"100%\" cellspacing=\"0\" cellpadding=\"0\">");

        for (const Row &row : section.rows) {
            QStringList keys;
            for (const char *id : row.actionIds)
                keys << currentKey(id);

            html += QStringLiteral("<tr><td width=\"130\" class=\"key\">%1</td><td>%2</td></tr>")
                            .arg(escape(keys.isEmpty() ? row.keys : keys.join(QStringLiteral(" / "))), row.text);
        }

        html += QStringLiteral("</table>");
    }

    html += QStringLiteral("</body></html>");
    return html;
}

}
