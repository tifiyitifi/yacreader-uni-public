# Reader preferences

The reader's remaining general preferences: whether the page information label
shows the time, which side the reading-history panel opens on, the magnifying
glass, scrolling, mouse mode, Escape behaviour and the Go To defaults. They are
the same in every comic, so they can be chosen before one is opened.

## What the reader sees

- **Display:** *Show time in current page information label* adds the clock
  line to the page information label.
- **Reading history:** *Show the panel on the* chooses Left or Right for the
  history side panel and the fullscreen history list.
- **Magnifying glass:** *Circular magnifying glass*, *Draw a ring around the
  circular magnifying glass* and *Ease cursor movement toward the edges* shape
  the loupe. The ring is available only while the loupe is circular.
- **Scroll behavior:** *Disable scroll animations and smooth scrolling*,
  *Do not turn page using scroll* and *Use single scroll step to turn page*
  choose how the wheel and scroll gestures behave.
- **Mouse mode:** *Only Back/Forward buttons can turn pages*, *Use the
  Left/Right buttons to turn pages.* or *Click the left or right half of the
  screen to turn pages.*
- **Escape key:** *Quit the reader* or *Cancel the active mode* chooses what
  Escape does, and the active-mode list explains the cancellation order.
- **Go To:** *Default jump (webtoon)*, *Default jump (reader)* and
  *Go To window opens on* (Page number or Relative jump) choose the relative
  jump sizes and the field the go-to window opens on when it does not remember
  the last one.
- **Scrolling the Options:** on every library Options page, the mouse wheel over
  an unfocused spin box, combo box or slider leaves its value alone. On the
  Reader page it scrolls the page; on the other pages it does nothing. A control
  that has keyboard focus keeps the wheel for itself.
- **Two entrances, one store.** The reader's **Options > General** page keeps
  its controls and behaviour. The library's **Options > Reader** page offers
  the same groups before a comic is opened. Both edit the reader's
  `YACReader.ini`; both read them again whenever their page is shown and save
  only the values that changed, so one process's edit is not overwritten by the
  other's Save; Cancel writes nothing. When the reader opens its Options and
  the library has changed a shared display, spread-joining or webtoon setting,
  the open comic applies it at once instead of waiting for Save.

## What is not here

- Brightness, contrast and Gamma need a page on screen and stay in the reader's
  Options.
- Reader shortcuts, Page Flow settings and session state such as window
  geometry, the last page or zoom are not general reader preferences.
- Display basics, spread joining and Webtoon processing have their own
  documents (`reader-display/`, `spread-join/`, `webtoon-processing/`).
