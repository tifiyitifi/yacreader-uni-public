# Two comics side by side - testing

## Automated

`compare_session_test` holds the page policy with no window: the link, the
difference, the end of the shorter comic, the clamp, the swap and the mode
transitions.

```
ctest --test-dir <build> -R compare_session_test --output-on-failure
```

`main_window_viewer_test` builds the real reader and holds the window half: the
two panes, the bulbs and rings, the click that takes the keyboard, the tools in
the panel, the shared title, the guard against page edit, the deletion of one
comic, the deletion switch of the side panel and the shared fit mode. It needs
the QML software backend and the offscreen platform, which CMake sets for it, so
run it through `ctest`:

```
ctest --test-dir <build> -R main_window_viewer_test --output-on-failure
```

Both suites are deterministic and self-contained: they build synthetic comics in
a temporary directory and isolate the settings under `qttest`. They write no
real library and no real book.

## Manual

The comparison is a live pair of widgets; the manual pass checks the parts a
fixture cannot see: the place of the overlay on a real page, the look of the
bulb and the rings on dark and light artwork, and the feel of a linked turn on a
book whose two halves were scanned differently.

Start the reader with this machine's launcher (the local build knowledge names
it) on a build tree that contains this change, and:

1. Open a comic, press the comparison key and check that the next comic of the
   list opens on the right, that the right pane has the lit bulb, and that the
   left pane shows the open rings because the comparison started unlinked.
2. Link the pages: neither page may move. Turn a page on the controlled pane and
   check the other follows by the same distance; unlink and check it does not.
3. Put the two panes on pages far apart, link, and turn to the end of the
   shorter comic. Check that it stays on its last page and that coming back
   restores the pair.
4. Click the other page: the bulb and the keys follow. Click the rings: the link
   toggles and the bulb does not move.
5. Swap the comics: each keeps its page and the bulb follows the comic. Leave
   with the exit key and check the comic of the pane that had the keys is the
   one still on screen.
6. Open the same comic as the second one and check the single title over the
   divider: it reads `◀ 同一本 <file> 同一本 ▶` with the current locale, and one
   red frame encloses both pages.
7. Open two different comics and check that a blue frame encloses the page of the
   pane with the bulb; press the switch key and check the frame moves with the
   bulb. Scroll or zoom the page and check the frame stays on the paper.
8. Start the page editor and try to open a comparison: nothing opens; leave the
   editor and open it again.
9. With a page manga, turn joining spreads on, then open a comparison: the
   switch goes off and the cross-page block disappears; close the comparison and
   check both come back.
10. Drag the splitter while a title is shown and check the title follows it.
11. Turn *Leave after a delete* on and delete the comic of one pane: the
    comparison closes and the other comic stays on screen. Turn it off and
    repeat: the pane that lost its comic says `No comic` and the comparison
    stays open. With the switch on, merge two books and let the merge remove the
    originals: the merge still removes both sides.
