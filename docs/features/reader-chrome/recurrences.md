# Reader chrome - recurrences

The defects that come back, and the couplings that make one fix break another.

| ID | Symptom | Held by |
| --- | --- | --- |
| R1 | "One Enter jumped twice, or it jumped down when I meant up" | F12 |
| R2 | "An empty page field does nothing on Enter" | F8 |
| R3 | "The name shows `book\page1.png` instead of `page1.png`" | F2 |

## R1 - the default button

The go-to window's buttons are ordinary `QPushButton`s, and a dialog makes them
auto-default. With the page field focused, Enter was taken by the first one (the
lower direction) before the field's own handler: the spy saw `-5` and then `5`.
Every button of the window now sets `setAutoDefault(false)`, and the Tab order is
explicit, so Enter belongs to the focused field. The keyboard fixture fails if a
default button comes back.

## R2 - the validated empty field

A `QLineEdit` with an `QIntValidator` whose minimum is 1 treats an empty string
as intermediate and does not emit `returnPressed`. The "empty field jumps by the
step" rule was therefore unreachable through the field's own signal. The event
filter handles Return on the page field when it is empty, before the line edit
sees it.

## R3 - the archive separator

The 7zip backend reports entries with the platform separator on Windows
(`book\page1.png`). The display strips directories, but the stored name is what
documents and tests read, so the loader normalizes it to `/` once. A test that
expects the archive's own form on one platform only would hide the difference.

## Couplings

| ID | Coupling |
| --- | --- |
| C1 | The default field and the remembered field answer the same question. Clearing *Remember* must not erase the answer, or checking it again would lose the reader's choice; the opening order is `LAST_FIELD` then `DEFAULT_FIELD` and either change can invert it. |
| C2 | The second page name comes from the page index, which is only the page on screen when the pair is really shown. `currentPageIsDoublePage()` is the one gate for a double page and a joined spread; asking the indexes alone names a page that is not drawn. |
| C3 | The two lines share the widget's `theme.infoLabelQSS`. A style put on one label only, or a new font size, drifts from the theme schema that `theme_schema_test` checks. |
