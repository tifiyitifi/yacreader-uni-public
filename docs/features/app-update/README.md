# App update

Checks for a newer YACReader Uni release and tells the reader where to get it.

## What the user sees

- **Check for updates in About.** Both the reader's and the library's About
  dialog have a **Check for updates** button next to **Changelog**. It asks the
  public release feed of the fork and reports the answer:
  - a newer version opens a dialog with the current version, the available
    version and **Open download page** / **Later**;
  - the same or an older published version reports that the installed version
    is the latest;
  - a failed request reports that the check failed and never says the app is
    up to date.
- **Updates in Options.** Both apps' **Options > General** page has an
  **Updates** group with **Check for updates at startup** (on by default) and
  **Check for updates now**. With the box unchecked, startup never contacts the
  network; the manual buttons still work.
- **Startup notice.** With the box checked, each app checks at most once a
  calendar day, sharing that day between the reader and the library. A newer
  version appears as a non-modal notice. **Later** (or closing it) remembers
  that version, so startup does not offer it again; the manual check still
  reports it. A failed or up-to-date startup check is silent and written to the
  log.
- **Downloading is left to the browser.** Opening the download page shows that
  release's installer and portable archive; the portable archive extracts to a
  single `YACReader Uni` folder. The app never downloads, replaces or installs
  files itself.

## What is not here

- No release publishing or mirroring. The check reads the public
  `tifiyitifi/yacreader-uni-public` repository's published GitHub releases; the
  fork's private release feed is never contacted.
- No install or update of the application binary, no code signing, no beta
  channel and no upstream `YACReader/yacreader` version feed.
- The old upstream check in `common/check_new_version.*` stays in the tree as
  unused fork-diverged code and is not called.
