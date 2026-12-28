# 0006 - Split the export target and wrap the file name editor

The export settings page showed the target as one `New file: <full path>` label and edited the file
name in a single-line `QLineEdit`. A merged automatic name joins both book names and can easily be
longer than the dialog width: the edit field scrolled the name out of sight, while the target label
turned the path into arbitrary wrapped fragments that could not be copied by part.

The target preview is now four separate read-only, selectable lines per settings page: the
`New file:` marker, the folder with its trailing separator, the file name stem and the extension
including its dot. The text is split from the resolved target path at its last dot, so automatic
names, custom names and the free-name ` (2)` suffix all update the same four lines. An empty export
replaces them with the existing skipped-archive message. Each line is its own label with word wrap
and plain-text selection, so a long path or file name wraps inside its own line and a line can be
copied without picking up the neighbouring parts.

The file name field is a `QPlainTextEdit`-based multi-line editor with word wrap at a word boundary
or anywhere, no horizontal scrollbar and a fixed height showing at least three lines (longer names
scroll vertically). It edits the same single logical file name as before: Enter is not inserted as
a line break, pasted line breaks are replaced by spaces, the field is trimmed when setting the
destination, and `.cbz` is still added when missing. The folder field stays a single-line input.

Rejected alternatives: keeping one wrapped `QLabel` (its pieces cannot be selected independently),
keeping the single-line `QLineEdit` (the whole long name stays invisible), and splitting the editor
into separate stem and extension inputs (the extension is fixed to `.cbz` by the export rules, so a
second editable field would only add a way to create an invalid target).
