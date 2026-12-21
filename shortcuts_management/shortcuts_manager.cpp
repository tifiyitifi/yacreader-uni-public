#include "shortcuts_manager.h"

#include "yacreader_global.h"

#include <QAction>
#include <QSettings>

#include <utility>

ShortcutsManager::ShortcutsManager()
{
    initDefaultShorcuts();
    migrateSpreadShortcuts();
    migrateSaveShortcut();
    migrateCutShortcuts();
    migrateCompareShortcuts();
}

void ShortcutsManager::initDefaultShorcuts()
{
#ifdef YACREADER_LIBRARY
    // ACTIONS
    defaultShorcuts.insert(FOCUS_SEARCH_LINE_ACTION_YL, Qt::CTRL | Qt::Key_F);
    defaultShorcuts.insert(CREATE_LIBRARY_ACTION_YL, Qt::Key_A);
    defaultShorcuts.insert(OPEN_LIBRARY_ACTION_YL, Qt::Key_O);
    defaultShorcuts.insert(UPDATE_LIBRARY_ACTION_YL, Qt::Key_U);
    defaultShorcuts.insert(RENAME_LIBRARY_ACTION_YL, Qt::Key_R);
    defaultShorcuts.insert(OPEN_COMIC_ACTION_YL, Qt::Key_Return);
    defaultShorcuts.insert(SHOW_HIDE_MARKS_ACTION_YL, Qt::Key_M);
    defaultShorcuts.insert(TOGGLE_FULL_SCREEN_ACTION_YL, Qt::Key_F);
    defaultShorcuts.insert(HELP_ABOUT_ACTION_YL, Qt::Key_F1);
    defaultShorcuts.insert(SET_ROOT_INDEX_ACTION_YL, Qt::Key_0);
    defaultShorcuts.insert(EXPAND_ALL_NODES_ACTION_YL, Qt::Key_Plus);
    defaultShorcuts.insert(COLAPSE_ALL_NODES_ACTION_YL, Qt::Key_Minus);
    defaultShorcuts.insert(OPTIONS_ACTION_YL, Qt::Key_C);
    defaultShorcuts.insert(SERVER_CONFIG_ACTION_YL, Qt::Key_S);
    defaultShorcuts.insert(QUIT_ACTION_YL, Qt::CTRL | Qt::Key_Q);
    defaultShorcuts.insert(TOGGLE_COMICS_VIEW_ACTION_YL, Qt::Key_V);
    // YACReader has the "Select all comics" action without a shortcut; the grid is a native
    // child window, so it gets the same key here through ComicsView::eventFilter.
    defaultShorcuts.insert(SELECT_ALL_COMICS_ACTION_YL, Qt::CTRL | Qt::Key_A);
    // the reading history is a page of the window, toggled the same way in the reader
    defaultShorcuts.insert(SHOW_HISTORY_ACTION_YL, Qt::CTRL | Qt::Key_H);
    // compare: `Shift+P` opens the two selected comics side by side. The reader's
    // four comparison keys sit on `Shift+P/L/O/K`, so the same modifier keeps the
    // block together across the two windows.
    defaultShorcuts.insert(COMPARE_COMICS_ACTION_YL, Qt::SHIFT | Qt::Key_P);

    // COMMANDS (used in keypressevent)
#else
    defaultShorcuts.insert(OPEN_ACTION_Y, Qt::Key_O);
    defaultShorcuts.insert(OPEN_LATEST_COMIC_Y, Qt::CTRL | Qt::Key_R);
    defaultShorcuts.insert(SHOW_HISTORY_PANEL_ACTION_Y, Qt::CTRL | Qt::Key_H);
    defaultShorcuts.insert(OPEN_FOLDER_ACTION_Y, Qt::CTRL | Qt::Key_O);
    defaultShorcuts.insert(OPEN_CONTAINING_FOLDER_ACTION_Y, Qt::CTRL | Qt::SHIFT | Qt::Key_O);
    defaultShorcuts.insert(DELETE_COMIC_ACTION_Y, Qt::Key_Delete);
    defaultShorcuts.insert(PERMANENT_DELETE_COMIC_ACTION_Y, Qt::SHIFT | Qt::Key_Delete);
    defaultShorcuts.insert(DELETE_COMICS_ACTION_YL, Qt::Key_Delete);
    defaultShorcuts.insert(DELETE_COMICS_PERMANENTLY_ACTION_YL, Qt::SHIFT | Qt::Key_Delete);
    defaultShorcuts.insert(OPEN_PREVIOUS_COMIC_ACTION_Y, Qt::CTRL | Qt::Key_Left);
    defaultShorcuts.insert(OPEN_NEXT_COMIC_ACTION_Y, Qt::CTRL | Qt::Key_Right);
    // `,` and `.` are the keys of `<` and `>`, which is also how the Chinese book marks are
    // typed, so they read as the comic before and the one after without needing Shift. They
    // are the left and the right side, so a manga comic reads them the other way round.
    defaultShorcuts.insert(OPEN_PREVIOUS_COMIC_NEW_WINDOW_ACTION_Y, Qt::ALT | Qt::Key_Comma);
    defaultShorcuts.insert(OPEN_NEXT_COMIC_NEW_WINDOW_ACTION_Y, Qt::ALT | Qt::Key_Period);
    // The jump that stays in this window keeps `;`; a window of its own takes `'`.
    defaultShorcuts.insert(OPEN_RANDOM_COMIC_ACTION_Y, Qt::ALT | Qt::Key_Semicolon);
    defaultShorcuts.insert(OPEN_RANDOM_COMIC_NEW_WINDOW_ACTION_Y, Qt::ALT | Qt::Key_Apostrophe);
    defaultShorcuts.insert(PREV_ACTION_Y, Qt::Key_Left);
    defaultShorcuts.insert(NEXT_ACTION_Y, Qt::Key_Right);
    defaultShorcuts.insert(LEFT_ROTATION_ACTION_Y, Qt::Key_L);
    defaultShorcuts.insert(RIGHT_ROTATION_ACTION_Y, Qt::Key_R);
    defaultShorcuts.insert(DOUBLE_PAGE_ACTION_Y, Qt::Key_D);
    defaultShorcuts.insert(DOUBLE_MANGA_PAGE_ACTION_Y, Qt::Key_J);
    // spread-join: K shows or hides the cross-page panel, which is where the
    // auto-join switch and the manual corrections live. Joining has no key of
    // its own: it is a setting, in the panel and in the options.
    defaultShorcuts.insert(SPREAD_PANEL_ACTION_Y, Qt::Key_K);
    defaultShorcuts.insert(GO_TO_PAGE_ACTION_Y, Qt::Key_G);
    defaultShorcuts.insert(OPTIONS_ACTION_Y, Qt::Key_C);
    defaultShorcuts.insert(HELP_ABOUT_ACTION_Y, Qt::Key_F1);
    defaultShorcuts.insert(SHOW_MAGNIFYING_GLASS_ACTION_Y, Qt::Key_Z);
    defaultShorcuts.insert(SET_BOOKMARK_ACTION_Y, Qt::CTRL | Qt::Key_M);
    defaultShorcuts.insert(SHOW_BOOKMARKS_ACTION_Y, Qt::Key_M);
    defaultShorcuts.insert(SHOW_INFO_ACTION_Y, Qt::Key_I);
    // `Shift+S` is pressed with the left hand only, which is the hand the mouse
    // leaves free while a rectangle is drawn. Plain `S` is page flow, and the
    // other `Shift` letters are the comparison view.
    defaultShorcuts.insert(OCR_CAPTURE_ACTION_Y, Qt::SHIFT | Qt::Key_S);
    // One save key for the whole reader: the current page in the normal reader,
    // the edit in cut mode, the merge in the comparison, the PNG in capture mode.
    defaultShorcuts.insert(SAVE_ACTION_Y, Qt::CTRL | Qt::Key_S);
    // cut mode: `Shift+N` opens it, `I` / `O` (or Up / Down) set the in and out
    // points and `Ctrl+Delete` marks a page for removal. Up / Down are borrowed
    // only while the mode is on; outside it they scroll as they always did.
    defaultShorcuts.insert(MARK_MODE_ACTION_Y, Qt::SHIFT | Qt::Key_N);
    defaultShorcuts.insert(MARK_IN_ACTION_Y, Qt::Key_I);
    defaultShorcuts.insert(MARK_OUT_ACTION_Y, Qt::Key_O);
    // Ctrl+Up / Ctrl+Down, not the bare arrows: the arrows scroll the page, and a
    // reader who presses them in cut mode expects the page to move, not a range
    // point to appear. Neither chord is used anywhere else in the reader.
    defaultShorcuts.insert(MARK_IN_ARROW_ACTION_Y, Qt::CTRL | Qt::Key_Up);
    defaultShorcuts.insert(MARK_OUT_ARROW_ACTION_Y, Qt::CTRL | Qt::Key_Down);
    defaultShorcuts.insert(MARK_PAGE_ACTION_Y, Qt::CTRL | Qt::Key_Delete);
    // preview: browse only the pages the cut plan keeps, without writing a file.
    defaultShorcuts.insert(PREVIEW_CUT_ACTION_Y, Qt::SHIFT | Qt::Key_V);
    // cut mode's segment list: PageUp / PageDown walk the marks (the bare arrows
    // still scroll the page), Shift+Left / Shift+Right jump to the ends of the
    // segment the page is on. The four keys are free in the reader; the pair
    // window has its own PageUp / PageDown for its steps.
    defaultShorcuts.insert(CUT_PREV_SEGMENT_ACTION_Y, Qt::Key_PageUp);
    defaultShorcuts.insert(CUT_NEXT_SEGMENT_ACTION_Y, Qt::Key_PageDown);
    defaultShorcuts.insert(CUT_SEGMENT_START_ACTION_Y, Qt::SHIFT | Qt::Key_Left);
    defaultShorcuts.insert(CUT_SEGMENT_END_ACTION_Y, Qt::SHIFT | Qt::Key_Right);
    // `Insert` splits the current range at the page on screen, the key the Split
    // tile of the segment list carries. It is free in the reader, and the action
    // only fires on the reading area, so the page number box keeps its overwrite.
    defaultShorcuts.insert(CUT_SPLIT_ROW_ACTION_Y, Qt::Key_Insert);
    // cut mode's plan history: Ctrl+Z / Ctrl+Shift+Z, as in LosslessCut and the
    // rest of the reader's editors. Neither chord is used outside the mode.
    defaultShorcuts.insert(CUT_UNDO_ACTION_Y, Qt::CTRL | Qt::Key_Z);
    defaultShorcuts.insert(CUT_REDO_ACTION_Y, Qt::CTRL | Qt::SHIFT | Qt::Key_Z);
    defaultShorcuts.insert(WEBTOON_UNDO_ACTION_Y, Qt::CTRL | Qt::Key_Z);
    defaultShorcuts.insert(WEBTOON_REDO_ACTION_Y, Qt::CTRL | Qt::SHIFT | Qt::Key_Z);
    // The manual cut switch, next to the other Shift gestures of the reader.
    // `X` is free; the comparison used to own Shift+X but moved to Shift+O and
    // Shift+K, and a stored value of that era is dropped by migrateCompareShortcuts.
    defaultShorcuts.insert(WEBTOON_MANUAL_CUT_ACTION_Y, Qt::SHIFT | Qt::Key_X);
    // The tool window's blocks: Ctrl+Alt+1..5, and Ctrl+Alt+0 for the way back.
    // ocr: the dialogue note of a turned page, next to the capture key.
    defaultShorcuts.insert(OCR_NOTE_ACTION_Y, Qt::CTRL | Qt::ALT | Qt::Key_N);
    defaultShorcuts.insert(PANEL_PAGE_ACTION_Y, Qt::CTRL | Qt::ALT | Qt::Key_1);
    defaultShorcuts.insert(PANEL_CUT_ACTION_Y, Qt::CTRL | Qt::ALT | Qt::Key_2);
    defaultShorcuts.insert(PANEL_VIEW_ACTION_Y, Qt::CTRL | Qt::ALT | Qt::Key_3);
    defaultShorcuts.insert(PANEL_HISTORY_ACTION_Y, Qt::CTRL | Qt::ALT | Qt::Key_4);
    defaultShorcuts.insert(PANEL_SETTINGS_ACTION_Y, Qt::CTRL | Qt::ALT | Qt::Key_5);
    defaultShorcuts.insert(RESET_PANEL_LAYOUT_ACTION_Y, Qt::CTRL | Qt::ALT | Qt::Key_0);
    defaultShorcuts.insert(CLOSE_ACTION_Y, Qt::Key_Escape);
    defaultShorcuts.insert(SHOW_DICTIONARY_ACTION_Y, Qt::Key_T);
    defaultShorcuts.insert(ADJUST_TO_FULL_SIZE_ACTION_Y, Qt::Key_W);
    // `V` was free in the reader (the library uses it to toggle the comics view); it is the
    // key the reader expects for "Fit to page".
    defaultShorcuts.insert(FIT_TO_PAGE_ACTION_Y, Qt::Key_V);
    defaultShorcuts.insert(SHOW_FLOW_ACTION_Y, Qt::Key_S);
    defaultShorcuts.insert(ZOOM_PLUS_ACTION_Y, Qt::Key_Plus);
    defaultShorcuts.insert(ZOOM_MINUS_ACTION_Y, Qt::Key_Minus);
    defaultShorcuts.insert(RESET_ZOOM_ACTION_Y, Qt::CTRL | Qt::Key_0);

    // main_window_viewer
    defaultShorcuts.insert(TOGGLE_FULL_SCREEN_ACTION_Y, Qt::Key_F);
    defaultShorcuts.insert(TOGGLE_TOOL_BARS_ACTION_Y, Qt::Key_H);
    defaultShorcuts.insert(CHANGE_FIT_ACTION_Y, Qt::Key_A);
    // viewer
    defaultShorcuts.insert(AUTO_SCROLL_FORWARD_ACTION_Y, Qt::Key_Space);
    defaultShorcuts.insert(AUTO_SCROLL_BACKWARD_ACTION_Y, Qt::Key_B);
    defaultShorcuts.insert(MOVE_DOWN_ACTION_Y, Qt::Key_Down);
    defaultShorcuts.insert(MOVE_UP_ACTION_Y, Qt::Key_Up);
    defaultShorcuts.insert(GO_TO_FIRST_PAGE_ACTION_Y, Qt::Key_Home);
    defaultShorcuts.insert(GO_TO_LAST_PAGE_ACTION_Y, Qt::Key_End);
    defaultShorcuts.insert(OFFSET_DOUBLE_PAGE_TO_THE_LEFT_Y, Qt::CTRL | Qt::SHIFT | Qt::Key_Left);
    defaultShorcuts.insert(OFFSET_DOUBLE_PAGE_TO_THE_RIGHT_Y, Qt::CTRL | Qt::SHIFT | Qt::Key_Right);
    // compare: the four tools sit on adjacent keys, `P O` over `K L`, so one hand reaches
    // them. `Shift+P` opens the two panes and, pressed again, gives the keyboard to the other
    // one; `Shift+L` turns the page link on and off, `Shift+O` swaps the two comics and
    // `Shift+K` leaves the view keeping the controlled comic. None of the four plain keys is
    // taken from the reader: `O` opens a comic, `L` rotates left and `K` is the cross-page
    // panel, all without the modifier.
    defaultShorcuts.insert(COMPARE_MARK_ACTION_Y, Qt::SHIFT | Qt::Key_P);
    defaultShorcuts.insert(COMPARE_LINK_ACTION_Y, Qt::SHIFT | Qt::Key_L);
    defaultShorcuts.insert(COMPARE_SWAP_ACTION_Y, Qt::SHIFT | Qt::Key_O);
    defaultShorcuts.insert(COMPARE_EXIT_ACTION_Y, Qt::SHIFT | Qt::Key_K);
    // mglass
    defaultShorcuts.insert(SIZE_UP_MGLASS_ACTION_Y, Qt::Key_BracketRight);
    defaultShorcuts.insert(SIZE_DOWN_MGLASS_ACTION_Y, Qt::Key_BracketLeft);
    defaultShorcuts.insert(ZOOM_IN_MGLASS_ACTION_Y, Qt::Key_Asterisk);
    defaultShorcuts.insert(ZOOM_OUT_MGLASS_ACTION_Y, Qt::Key_Underscore);
    defaultShorcuts.insert(RESET_MGLASS_ACTION_Y, Qt::Key_Slash);

#ifdef Q_OS_MACOS
    defaultShorcuts.insert(NEW_INSTANCE_ACTION_Y, Qt::Key_N);
#endif

#endif
}

// spread-join: `K` used to join the two halves of a spread and `Shift+K` (and
// `Ctrl+Shift+P` before that) showed the cross-page panel. The panel owns `K`
// now and the join action keeps no key. A value stored by an older build would
// override the new default, so the two entries are dropped once, guarded by a
// marker so a key the reader sets afterwards is never touched.
void ShortcutsManager::migrateSpreadShortcuts()
{
#ifdef YACREADER
    QSettings s(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    s.beginGroup("shortcuts");
    if (s.value("SPREAD_KEYS_MIGRATED", false).toBool()) {
        return;
    }
    s.remove(SPREAD_PANEL_ACTION_Y);
    s.remove(SPREAD_JOIN_ACTION_Y);
    s.setValue("SPREAD_KEYS_MIGRATED", true);
#endif
}

// Ctrl+S used to be the OCR capture's own key. A reader who changed it meant
// "the save key", so the stored value moves to the one action that now saves
// whatever the reader is doing. Guarded by a marker so a key set afterwards is
// never touched.
void ShortcutsManager::migrateSaveShortcut()
{
#ifdef YACREADER
    QSettings s(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    s.beginGroup("shortcuts");
    if (s.value("SAVE_KEY_MIGRATED", false).toBool()) {
        return;
    }
    const QVariant previous = s.value(QStringLiteral("OCR_SAVE_ACTION_Y"));
    if (previous.isValid() && !s.contains(SAVE_ACTION_Y)) {
        s.setValue(SAVE_ACTION_Y, previous);
    }
    s.remove(QStringLiteral("OCR_SAVE_ACTION_Y"));
    s.setValue("SAVE_KEY_MIGRATED", true);
#endif
}

void ShortcutsManager::migrateCutShortcuts()
{
#ifdef YACREADER
    QSettings s(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    s.beginGroup("shortcuts");
    if (s.value("CUT_KEYS_MIGRATED_2", false).toBool()) {
        return;
    }
    // The first build of cut mode used Backspace. It is the key to drop, not a
    // choice to keep: a stored Backspace would hide the new Ctrl+Delete default.
    if (s.value(QStringLiteral("MARK_PAGE_ACTION_Y")).toString().compare(QStringLiteral("Backspace"), Qt::CaseInsensitive) == 0) {
        s.remove(QStringLiteral("MARK_PAGE_ACTION_Y"));
    }
    // The same for the bare arrows of the first build: they belong to scrolling,
    // and a stored Up/Down would hide the Ctrl+Up / Ctrl+Down defaults.
    for (const char *id : { "MARK_IN_ARROW_ACTION_Y", "MARK_OUT_ARROW_ACTION_Y" }) {
        const QString key = QString::fromLatin1(id);
        const QString stored = s.value(key).toString();
        if (stored.compare(QStringLiteral("Up"), Qt::CaseInsensitive) == 0 || stored.compare(QStringLiteral("Down"), Qt::CaseInsensitive) == 0) {
            s.remove(key);
        }
    }
    s.setValue("CUT_KEYS_MIGRATED_2", true);
#endif
}

// The comparison used Shift+X twice: first to swap the two comics, then to leave
// it. It now uses Shift+O and Shift+K, and Shift+X is the manual cut switch. A
// stored value would override the new defaults and make the two actions fight
// for one key, so exactly Shift+X is dropped once; any other key the reader
// chose for the comparison is kept.
void ShortcutsManager::migrateCompareShortcuts()
{
#ifdef YACREADER
    QSettings s(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    s.beginGroup("shortcuts");
    if (s.value("COMPARE_KEYS_MIGRATED", false).toBool()) {
        return;
    }
    for (const char *id : { "COMPARE_SWAP_ACTION_Y", "COMPARE_EXIT_ACTION_Y" }) {
        const QString key = QString::fromLatin1(id);
        if (s.value(key).toString().compare(QStringLiteral("Shift+X"), Qt::CaseInsensitive) == 0) {
            s.remove(key);
        }
    }
    s.setValue("COMPARE_KEYS_MIGRATED", true);
#endif
}

void ShortcutsManager::resetToDefaults()
{
    // TODO reset to defaults
}

QString ShortcutsManager::getShortcut(const QString &name)
{
#ifdef YACREADER
    QString filePath = "/YACReader.ini";
#else
    QString filePath = "/YACReaderLibrary.ini";
#endif
    QSettings s(YACReader::getSettingsPath() + filePath, QSettings::IniFormat);
    s.beginGroup("shortcuts");

    return s.value(name, defaultShorcuts.value(name)).toString();
}

// `,` and `.` are the unshifted keys of `<` and `>`, and the reader opens the comic before and
// the one after with them. Writing the symbol next to the key keeps the pair readable in the
// guide and in the shortcut list; the stored key and the editor keep the plain form. Only
// those two entries carry the reading: another command remapped to a comma keeps its key.
QString ShortcutsManager::displayText(const QString &shortcut, const QString &actionId)
{
    if (actionId != QLatin1String(OPEN_PREVIOUS_COMIC_NEW_WINDOW_ACTION_Y) &&
        actionId != QLatin1String(OPEN_NEXT_COMIC_NEW_WINDOW_ACTION_Y))
        return shortcut;
    if (shortcut.endsWith(QLatin1Char(',')))
        return shortcut + QStringLiteral(" (<)");
    if (shortcut.endsWith(QLatin1Char('.')))
        return shortcut + QStringLiteral(" (>)");
    return shortcut;
}

void ShortcutsManager::saveShortcut(QAction *action)
{
#ifdef YACREADER
    QString filePath = "/YACReader.ini";
#else
    QString filePath = "/YACReaderLibrary.ini";
#endif
    QSettings s(YACReader::getSettingsPath() + filePath, QSettings::IniFormat);
    s.beginGroup("shortcuts");

    return s.setValue(action->data().toString(), action->shortcut().toString());
}

void ShortcutsManager::registerActions(const QList<QAction *> &a)
{
    actions = a;
}

bool ShortcutsManager::checkConflicts(const QKeySequence &shortcut, const QAction *dest)
{
    if (shortcut.isEmpty())
        return false;

    for (QAction *action : std::as_const(actions)) {
        if (action != dest) // if the same shortcut is setted there is no conflict
            if (action->shortcut() == shortcut)
                return true;
    }

    return false;
}

CompareKeysLayout ShortcutsManager::compareKeysLayout()
{
#ifdef YACREADER
    QSettings s(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    s.beginGroup("compare");
    const int stored = s.value("keysLayout", static_cast<int>(CompareKeysLayout::ToggleAndSwitch)).toInt();
    return stored == static_cast<int>(CompareKeysLayout::SwitchAndExit)
            ? CompareKeysLayout::SwitchAndExit
            : CompareKeysLayout::ToggleAndSwitch;
#else
    return CompareKeysLayout::ToggleAndSwitch;
#endif
}

void ShortcutsManager::setCompareKeysLayout(CompareKeysLayout layout)
{
#ifdef YACREADER
    QSettings s(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    s.beginGroup("compare");
    s.setValue("keysLayout", static_cast<int>(layout));
#endif
}
