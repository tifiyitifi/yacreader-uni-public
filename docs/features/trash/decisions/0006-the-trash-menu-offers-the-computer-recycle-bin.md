# 0006 - The Trash menu offers the computer recycle bin beside the permanent delete

Date: 2026-12-23
Status: accepted

## Context

The Trash page lists the comics waiting inside the libraries. Deleting one from
that page used to mean pressing **Shift+Delete**, which erases the file for good;
the only route to the computer's recycle bin was the separate **Manage trash…**
dialog, which already had its own **Move to the recycle bin** button. The
right-click menu of a waiting comic showed the warning-only **Delete selected
comics** entry (which only explained Shift+Delete) and **Delete selected comics
permanently**.

A reader who wanted to hand a waiting file to the computer's recycle bin from the
Trash page had no entry for it, and the permanent entry did not say in its own
wording that the file cannot be recovered.

## Decision

On the Trash page's right-click menu, build two menu-local actions when the
selection holds waiting rows:

- **Delete to the computer recycle bin** uses `recycleTrashComicFromLibrary()` and
  asks a confirmation that names the computer recycle bin.
- **Delete permanently (cannot be recovered)** keeps the permanent deletion and
  asks a confirmation that states the file cannot be recovered.

The warning-only **Delete selected comics** entry of the other pages is left out
of this menu, and the shared permanent action is not shown there either. The new
actions are owned by the menu, carry no shortcut and are not added to the
shortcut editor or the toolbar; **Shift+Delete** keeps working through the
window's existing permanent action. Every other page's menu, the **Manage trash…**
dialog, the delete-policy options, the reader and the local server are unchanged.
Both confirmations always ask, default to **No**, and list the stored paths with
**Open containing folder**. A successful recycle emits `trashChanged()`; a
cancelled or failed one leaves the row in the Trash.

## Consequences

- The Trash page offers both deletion destinations where the reader acts on a
  waiting comic, with wording that says which one can be recovered.
- The computer recycle bin is still not a store of the library: a recycled file
  has no `trash_comic` row and the Trash page cannot show or restore it.
- The two menu strings, the two confirmation strings and the recycle failure
  message are maintained in `zh_CN`, with the traditional forms in `zh_TW` and
  `zh_HK`.

## Alternatives rejected

- Change the shared permanent action and its confirmation: that wording would
  change the reader and the shortcut editor as well, although only the library
  Trash page was meant to change.
- Reuse the private confirmation helper of `TrashDialog`: it belongs to the
  dialog, and moving it would make the dialog a dependency of the page menu.
