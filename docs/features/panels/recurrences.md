# Floating panels - what comes back

`rules.md` says what the feature must do. This file says **how the rule set
fails**: the complaints that return, and the couplings that make fixing one of
them break another.

The `Held by` column names the fixture that holds a symptom; the rule that
states the behaviour is in `rules.md`, and its `F:` token names the same
fixture.

## R - the complaints that return

| ID | Symptom | Mechanism | Held by | Comes back if |
| --- | --- | --- | --- | --- |
| R1 | A panel drifts to another place when the reader is resized | The place was recomputed from pixels that were already stale, or only the caller reapplied the fraction | `aFractionPanelSurvivesAResize` | A new panel applies a fraction once instead of storing it |
| R2 | A panel is dragged off the window and cannot be brought back | The drag moved the panel without clamping, or the clamp used a size the panel no longer had | `draggingAPanelClampsItToTheReader` | A new drag path skips `clampToParent()` |
| R3 | The settings file churns during a drag | The place or the size was written on every move | `aDragWritesItsPlaceOnlyAtTheEnd`, `theGripResizesThePanelAndStoresItOnce` | A new gesture writes from `mouseMoveEvent` |
| R4 | The window jumps to the default corner on its own | The default place was written to the store, so the next opening read a fraction that no longer meant "default" | `aDoubleClickReturnsThePanelToItsDefaultPlace` | `storePosition()` writes a negative fraction |
| R5 | A folded section opens again after a book change | The fold lived in the window, not under the section id | `aFoldIsRememberedForTheSectionId` | A section is rebuilt with a fold flag defaulting to open |
| R6 | A hidden section reappears after a reorder | Rebuilding the layout showed every widget instead of the wanted set | `aHiddenSectionIsNotShownByAReorder` | Reordering is done by widget order alone |
| R7 | Dragging a section title moves the whole window | The title handle targeted the window instead of the section controller | `theWindowTitleMovesTheWindowNotTheSections`, `aDroppedSectionLandsAtTheInsertionLine` | A new title bar is built with a panel target |
| R8 | A drop lands one place off | The dragged section was counted among the places it could land in | `aDroppedSectionLandsAtTheInsertionLine` | The insertion index is computed over every section |
| R9 | A block paints a second ground over the glass | A section or its body took the interface palette instead of staying transparent | `theToolWindowColoursStayReadableOnEveryTheme`, `theSectionGroundIsNotTheSystemPalette` | A section sets `autoFillBackground` or a background sheet, or a `QScrollArea` turns it back on for the content it is given |
| R10 | A stack panel is destroyed twice on teardown | A panel on the stack was reparented to another stack widget that outlived the declaration order | `aDroppedSectionLandsAtTheInsertionLine` | A fixture declares its parent after the panel |
| R11 | The tools of a window are behind blocks: the reader opens one, hunts for the action, and scrolls for undo | The window was the sections' titles plus the one open block; the height was the stack's, not the content's | `theToolsAreGroupedInReadingOrder`, `theUndoButtonNeedsNoScroll` | A new tool is added as a section with a title instead of a group of the surface |
| R12 | A block of the tool window grows a window shell of its own: a position key, a fade, a close or a drag over the page | The block was written as a standalone panel and then embedded behind a flag, so both sets of machinery stayed in it | `theCrossPageBlockFollowsTheToolWindow` | A new block is built with its own frame, place or fade instead of letting the window own them |
| R13 | Scrolling a section changes a field under the pointer | A spin box, combo box or slider takes the wheel while unfocused, and the section did not attach a wheel guard to its content | `theWheelScrollsTheSectionOverAnUnfocusedField` | New section content is attached without `WheelGuard::watch()` |

## C - the couplings

| ID | Coupling | What breaks if it is ignored |
| --- | --- | --- |
| C1 | The store and the configuration | The store reads the configuration's settings each time; caching the pointer means a store built before `Configuration::load()` writes nowhere |
| C2 | The default place and a resize | The default place is written as a negative fraction, so a resize follows the edge; storing the pixel corner instead freezes the first window's edge |
| C3 | The drag threshold and a click | A title is both a click target and a drag surface; a threshold of zero eats clicks, a large one makes the drag feel stuck |
| C4 | The window's title and a section's title | Both are drag handles with different meaning; wiring one to the other moves the wrong thing |
| C5 | The insertion line and the stretch | The line must stay before the stretch that keeps the sections at the top; putting it after the stretch draws it off the bottom |
| C6 | The fold and the window size | A fold changes what the layout needs, never the size the reader chose; calling `resize()` from a fold makes the window jump under the pointer |
