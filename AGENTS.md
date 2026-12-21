# AGENTS GUIDANCE

Repository-specific guidance for AI agents. Generic C++/Qt conventions are deliberately omitted.

## Build

Out-of-source builds only — CMake aborts on an in-source build.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel <num_cpus>
```

Windows (what CI does: MSVC 2022 + Ninja + Qt 6.9.3):

```bat
call "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DDECOMPRESSION_BACKEND=7zip -DPDF_BACKEND=pdfium -DCMAKE_PREFIX_PATH=C:\Qt\6.9.3\msvc2022_64
cmake --build build --parallel
```

- Qt **6.9+** is required for normal builds (`Qt6::GuiPrivate` is linked); `BUILD_SERVER_STANDALONE=ON` drops to Qt 6.4+ and builds only the headless server plus its shared libs. `INSTALL.md` still claims Qt 6.7 — `CMakeLists.txt` is authoritative.
- Backend defaults: `DECOMPRESSION_BACKEND` = 7zip on Windows/macOS, libarchive elsewhere; `PDF_BACKEND` = pdfium (Windows), pdfkit (macOS), poppler (Linux). Valid values are validated at configure time.
- Windows/macOS binaries land in `build/bin`.
- Every new YACReader-owned target must call `yacreader_apply_build_options(<target>)` (`cmake/CompilerOptions.cmake`): it sets `QT_DISABLE_DEPRECATED_UP_TO`, Release LTO, MSVC `/permissive-` / `NOMINMAX`, and the 7z runtime copy. Do not apply it to `third_party/` targets.
- The 7zip backend loads `utils/7z.dll` (`7z.so` elsewhere) next to the executable; a POST_BUILD step copies it from `dependencies/7zip` (`cmake/SevenZipRuntime.cmake`). To run apps or tests on Windows, `dependencies/pdfium/win/x64` and the Qt `bin` directory must be on `PATH`.
- Only **Windows 10/11 + MSVC 2022 + Qt 6.9.3/6.12** is verified. Windows is the only supported platform: the macOS and Linux builds are not tested here and are not guaranteed to work.

## Running

The local build does not deploy the Qt or pdfium binaries next to the executables, so `<build>/bin/YACReader.exe` fails with `0xC0000135` when started on its own: the Qt `bin` directory and `dependencies/pdfium/win/x64` have to be on `PATH`. Start the apps through a launcher, never by double-clicking the exe.

- The launchers are machine-specific (they carry absolute paths), so they live in a gitignored directory instead of this file. On this machine they are `.ai_tmp/run/*.cmd`, one per app and build tree, with `_env.cmd` holding the shared setup; the inventory is in `.ai_tmp/build-knowledge/`.
- `.ai_tmp/` is not part of the repository: a fresh clone or a new `git worktree` starts with no launchers and no build directory. Copy them, or run from the worktree that has them.
- A change the reader can see is not finished until it has been opened. End the task by naming the launcher to run, the build tree it starts (debug or release), and any state the check needs (a toggle that is off by default, the sample comic).

## Build Knowledge

Machine-specific build facts stay out of this file and out of git. Anything that is true of *one* dev box rather than of the project — where the compiler, Qt, CMake and Ninja actually live, which Qt version and modules are installed, where packaged runtime DLLs came from, which packaging tools exist, how the apps are launched, and the workarounds that made a build or a test suite succeed — belongs in `.ai_tmp/build-knowledge/` (gitignored).

- One topic per Markdown file, named after the topic, e.g. `windows-msvc-qt-toolchain.md`, `qt614-deprecated-api-fixes.md`, `cmake4-fetchcontent-workaround.md`.
- Open each file with the platform, the build configuration it applies to, and the date it was written, then say what was confirmed by a real build versus merely assumed.
- Read the existing files there before configuring a build, and extend the matching file instead of adding a near-duplicate.
- Record the fixes, not just the errors: if a build needed extra flags, a patched dependency or a downgraded tool, that is the part worth keeping.
- Never commit the directory and never quote its absolute paths in changes intended for upstream.

## Local Files

The repository is shared and may be published; the machine it was built on is not.

- Tracked files — source, docs, tests, fixtures, comments, translations, commit messages — never carry a real local path, library root, comic title or file name. Use stand-ins that keep the shape: `a.cbz`, `book-a`, `C:\work\library`, `D:\work\books`, `USER`.
- A real path, title or page number that genuinely explains a bug belongs under `.ai_tmp/local_text/<topic>/` (gitignored), or in a plain description ("a webtoon whose paper is black"), never in a tracked file. Tests and fixtures that need real book content live there too, not in `tests/`.
- Before committing, read the staged diff for `C:\`, `D:\`, `/Users/`, `/home/`, the library root name and the comic titles; only stand-ins may match. If a commit leaks one, rewrite it (amend or squash) instead of adding a cleanup commit.
- `.ai_tmp/local_text` is the only local-content directory this file names. The design notes themselves stay generic enough to be moved into the repository once reviewed.

### `.ai_tmp` history

`.ai_tmp/` is not tracked, so rewriting a file there would silently destroy the only copy. Every subdirectory keeps its own history:

- Before rewriting a topic, create `<topic>/history/v<N>-<YYYYMMDD-HHmm>/` and move — never delete — the files being replaced into it.
- `<N>` rises by one per revision; the timestamp is when that revision was replaced. The new revision stays directly in `<topic>/`.
- `history/` needs no `.gitignore` entry of its own: it lives under `.ai_tmp/`, and tracked files never point into it.

### Commit gate

`scripts/check-local-paths.ps1` reads a change before it becomes a commit or a push: a local path, a local data file, a term from `.ai_tmp/local_text/deny-list.txt`, and a non-Latin title written next to a page number. The stand-in roots it accepts are in the script; the only local input is the deny list.

- Content is read as bytes, not as diff text: a file is decoded as UTF-8, then as the ANSI code page, then as UTF-16 when it holds NUL bytes. A binary is scanned too. In a binary only this machine's own roots (the worktree path, the user profile, the home directory, and every root in the semicolon-separated `YACREADER_PRIVATE_ROOTS`) and the deny list fail; a path it carries is a warning, because a vendor library embeds its build machine's paths.
- Default mode checks the staged files and their names; with nothing staged it checks the changed files of the working tree. `-All` audits every tracked file and only warns about a local path that is already committed, so the mode stays usable. `-Message` checks a commit message: `-MessageFile` names it, and `COMMIT_EDITMSG` is read when it is not given.
- `-Pushed` reads the refs git writes to the pre-push hook on stdin and audits every commit about to leave, one commit at a time: its added lines, its message and its binary files. A path added and removed again inside the range is therefore still seen, and tag messages are checked too. Run by hand, the upstream (or every unpushed commit) is used.
- A path inside `tests/` is not exempt: the stand-in roots (`C:\work\library`, `C:/comics/a.cbz`, `D:\work\books`) are what a fixture may use, and a real path there still fails. They are the exact documented roots, with either separator; `tmp`, `temp`, `out` and `another` are accepted only on `C:`, as in `C:/tmp/a.png`. A real path under any other root, such as another drive's `comics` folder, is local and fails.
- The deny list belongs to the machine, not to one checkout: it is looked up in every worktree of the clone. A missing list exits 2 instead of silently dropping the private-term check (`-AllowMissingDenyList` overrides), and a one- or two-character term is not searched in binaries, where it would match by chance.
- Every run starts with a self-test of the patterns, the public roots and the fixture roots; if one stops answering its sample the script exits 2 instead of reporting a green tree.
- `scripts/install-git-hooks.ps1` installs four hooks that run the check: `pre-commit` (staged), `commit-msg` (`-Message "$1"`, so a merge message is checked where git keeps it, in `MERGE_MSG`), `pre-merge-commit` (staged — git runs `pre-commit` only for `git commit`, so a conflict-free merge would otherwise be checked for its message alone) and `pre-push` (`-Pushed`: the refs on stdin, which is what catches a commit made with `--no-verify`). Hooks are per clone and not tracked; worktrees share the hooks directory, so one install covers them. `-Remove` takes them out, `-Force` replaces a hook another tool wrote.
- **A fresh clone, or another machine, has no gate until `scripts/install-git-hooks.ps1` runs**, and the deny list is gitignored, so it has to be rebuilt there too. CI does not run the check, and `--no-verify` skips all four hooks; the `pre-push` check is the last one that can still catch what a commit let through. It cannot be `-All`: that mode downgrades a local path to a warning, so a path leaked by `--no-verify` passed it when this was first tried.
- When no PowerShell is found the hooks print a note and let the commit through (they fail open) rather than block work on a machine that cannot run the script.
- The script is ASCII on purpose: Windows PowerShell 5.1 reads a `.ps1` without a BOM as ANSI, and a literal Chinese character in a pattern would throw before the check runs. Verify `-All` and a real staged diff under 5.1, not only under `pwsh`.
- `scripts/test-check-local-paths.ps1` runs the gate against throwaway repositories (staged text, a message, `-All`, a push whose leak was added and removed again, a pushed message, a pushed ref that is not HEAD, a missing deny list, ANSI content) and is what a change to the gate has to pass.

## Tests

```bash
ctest --test-dir build --output-on-failure
ctest --test-dir build -R <test_name> --output-on-failure   # single test
```

- ~48 Qt Test executables, one subdirectory each in `tests/`, registered with `add_test`; new suites must be added to `tests/CMakeLists.txt`.
- Widget/Qt GUI tests use `QTEST_MAIN`; `QT_QPA_PLATFORM=offscreen` is injected per test in CMake, so run them through `ctest` — the bare binary fails on a headless machine.
- `library_window_test` and `main_window_viewer_test` build the real windows: the applications compile their GUI into `yacreaderlibrary_gui` / `yacreader_gui` OBJECT libraries, and the tests link the same objects instead of a copy of the sources. Keep new GUI sources in those libraries, or the tests will not see them. They also need `QT_QUICK_BACKEND=software` for the QML comics grid, which is set next to the platform in CMake.
- Those two tests need their settings isolated: `QStandardPaths::setTestModeEnabled(true)` before `QApplication`, and an assertion that `YACReader::getSettingsPath()` is under `qttest`. Without it a test writes the developer's real library list. A modal dialog opened while the window loads cannot be answered offscreen and hangs the test, so a fixture that leaves something for the window to ask about turns into a timeout, not a failure.
- `library_load_benchmark` is registered as a test too; it measures timings, so do not treat its output as a correctness gate.
- Tests and fixtures that need a real book, a real library or a real local path live under `.ai_tmp/local_text/` and are run by hand; `tests/` only sees stand-ins and synthetic fixtures.
- Schema changes must bump `DB_VERSION` and extend `tests/database_migration_test` (see Database).

## Feature Development: Spec, Test, Behaviour

Every feature change follows the same order, whatever its size: a written
specification, a failing test, the implementation, then the surfaces. The names
below are the vocabulary, not a new framework.

- **Spec first (SDD).** A behaviour change starts as a row in the matching
  `docs/features/<feature>/rules.md`: id, the behaviour as one sentence, its
  failure shape, its source, and the coverage tokens. If the feature has no
  document, add one in the same five-part shape (`README.md`, `design.md`,
  `rules.md`, `testing.md`, `recurrences.md`) instead of parking the decision in
  a commit message. One behaviour has one home; a second telling drifts. A change
  of shape also gets a `decisions/<nnnn>-...md` record. A row without a source is
  a guess, and a row without coverage (`F:`, `D:`, `C`, `M` or `-:<reason>`) is
  unfinished.
- **Test first (TDD).** Write the fixture named by the row before the code, run
  it, and watch it fail for the reason the row gives. If the seam is not reachable
  yet, add the minimal declaration the test needs, still see it fail, then
  implement. A change with no reader-visible behaviour still gets a unit test for
  its pure seam (a layout function, a parser, an interface) or a stated reason
  why none can hold it. Tests are deterministic and self-contained: synthetic
  images, fake collaborators, temp settings; a real book, model or library stays
  in `.ai_tmp/local_text/` and is run by hand.
- **Behaviour names (BDD style only).** A Qt Test slot is a sentence about what
  the reader or the code does: `aTurnedSliceIsRecognisedFromItsStoredBands`,
  not `testOcr` or `check2`. One leading Given/When/Then comment is allowed when
  the slot name leaves the setup or the expected result unclear. There is no
  Gherkin, no step definitions and no second copy of the scenarios in a non-code
  file: the register row plus the behaviour-named slot is the executable example.
- **Finish the surfaces in the same commit.** The row, the slot, the
  implementation, `README.md` if the reader sees it, `design.md` if the mechanism
  moved, the panel help and `YACReader/feature_guide.cpp` if a visible feature or
  key was added, and the `zh_CN` / `zh_TW` / `zh_HK` strings the change needs.
  `testing.md` changes only when a suite appears or the manual check changes.
- **The checks close the loop.** The suites the row names, then
  `scripts/check-webtoon-rules.ps1` and `scripts/check-local-paths.ps1`, then the
  formatter. A rule that names a slot nobody wrote, a decision that does not
  exist, or an id used twice in one register is a build failure, not a review
  note.

The existing feature documents and their registers are the model: the page
cutter (`P`/`M`/`S`/`R`/`C`/`E`/`K`/`L`/`V`/`T`), webtoon slicing
(`A`–`E`, `G`, `H`, `I`), webtoon processing (`W`). `docs/features/README.md`
owns the id spaces, the coverage tokens and the sentence each document owns; do
not repeat them here.

## Code Formatting

CI runs `clang-format -style=file -i` over every `.c/.cpp/.h/.m/.mm` and fails on any diff.

- Run from the repo root, recursively: `scripts\clang-format-windows.cmd` (or `.ps1`), `scripts/clang-format-linux.sh`, `scripts/clang-format-macos.sh`.
- Root `.clang-format`: WebKit base, `ColumnLimit: 0`, `PointerAlignment: Right`, braces attached except after functions/classes, `SortIncludes: CaseSensitive` with `IncludeBlocks: Regroup` (self, `"project"`, `<Q...>`, other).
- `third_party/*` ships its own `.clang-format` to stay unformatted; `.editorconfig` mandates UTF-8, LF, 4 spaces.

## Translations

Use the CMake targets, never hand-rolled `lupdate` over a file subset.

```bash
cmake --build build --target update_translations    # add --config Release on multi-config generators
cmake --build build --target release_translations   # builds the .qm files
```

- `update_translations` rewrites both locale `.ts` files and the `*_source.ts` templates for all apps; `*_source.ts` are templates, not shipped locales.
- Never run `lupdate` on selected QML files: the rest get marked obsolete. `YACReaderLibrary` configures `qt_add_translations(...)` over full target sources plus its QML list.
- This fork maintains only English and Chinese: translate new strings into `zh_CN`, and their traditional form into `zh_TW` and `zh_HK`. The other locale files are refreshed by `update_translations` but their strings are left as upstream ships them (usually unfinished); do not fill them. Edit the `.ts` files as UTF-8, never through a PowerShell text round-trip.
- `zh_CN` still carries ~190 historical `unfinished` strings (smart lists, reading lists, Comic Vine, …) that predate the unified-library work. Fill them in `zh_CN` before a release, then copy their traditional forms into `zh_TW`/`zh_HK`.
- A source build does not put `.qm` files in `<build>/bin/languages` — only `ci/win/create_installer.cmd` and `compileOSX.sh` collect them — so an app run straight from `build/bin` only offers "System default" in the language list. For a dev build, run `release_translations` and copy `<build>/YACReaderLibrary/*.qm` and `<build>/YACReader/*.qm` into `<build>/bin/languages`. This is deliberately not a CMake POST_BUILD step so release packaging stays unaffected.

## In-App Feature Guide

The reader's About dialog (`F1`) has a **Features** tab: the user-visible reference for what the reader does, section by section, with the key that is bound to each feature. Its content is built by `YACReader/feature_guide.cpp` and given to the dialog by `MainWindowViewer::setupUI()` through `HelpAboutDialog::setFeatureGuideProvider()`. The dialog rebuilds the page every time it opens, and the keys are read from `ShortcutsManager`, so the guide shows the user's current shortcuts instead of a copy that can drift.

- A user-visible reader feature is not finished until it is described there. Add or update its row: the section, one `tr()` string with the feature and what it does, and either the `*_ACTION_Y` id whose key it uses or the literal gesture. `Shift+P` / `Shift+L` / `Shift+O` / `Shift+K` are the canonical example — they exist there because they are easy to forget.
- The strings are in the `FeatureGuide` context. After `update_translations`, translate new ones into `zh_CN` and copy their traditional form into `zh_TW`/`zh_HK`, like any other string.
- The tab only exists when a provider is set, so `YACReaderLibrary` does not show it. That is deliberate; the guide documents the reader.

## Architecture

Three apps share static libraries: `YACReader` (viewer), `YACReaderLibrary` (GUI manager), `YACReaderLibraryServer` (headless HTTP server).

Link order, low to high: `yr_global` → `naturalsort`, `epub_page_index`, `concurrent_queue`, `worker` → `common_all` → `comic_backend` (plus `cbx_backend`, `pdf_backend_iface`) → `db_helper` → `library_common` → `common_gui` → `rhi_flow_reader` / `rhi_flow_library`.

- `YACReaderLibrary/CMakeLists.txt` defines both `library_common` and `db_helper`; that is why it is always added, even for `BUILD_SERVER_STANDALONE=ON`, where the GUI subdirectories and the `YACReader` app are skipped.
- `server`, `cbl`, `cbl_gui` live under `YACReaderLibrary/{server,cbl}` and are shared with the headless server.
- Shared sources are compiled into different apps via the `YACREADER` / `YACREADER_LIBRARY` defines, which also select the app-specific `theme.h` / `theme_factory`.
- `theme_manager` is intentionally outside `common_gui` because it depends on those app-specific `Theme` structs.
- Backends resolve at configure time into INTERFACE targets (`pdf_backend_iface`, `decompression_backend_iface`); backend-specific sources are selected in CMake, not with `#ifdef` in shared code.
- RHI coverflow shaders are GLSL 450 sources in `common/rhi/shaders/`, compiled by `qt_add_shaders()` under the `/shaders` prefix.
- YACReaderLibrary QML, themes and assets are embedded through explicit file lists (`yacreaderlibrary_qml_files`, `yacreaderlibrary_qml_translation_files`, `yacreaderlibrary_theme_files`, …) fed to `qt_add_resources`. A new QML file missing from both QML lists silently disappears from the binary and from translations.
- The page cutter has a tracked feature document at `docs/features/page-cut/`: `design.md` for the plan model, the save flow and the pair window, `rules.md` for the case register, `decisions/` for why a rule changed. A change to a cutting rule updates it; the real books, pages and paths stay in `.ai_tmp/local_text/`, never in the document.
- The webtoon cutter has a tracked feature document at `docs/features/webtoon-slicing/`: `design.md` for the evidence layers and the invariants, `rules.md` for the case register, `recurrences.md` for the defects that return, `decisions/` for why a rule changed. A change to a cutting rule updates it, and `scripts/check-webtoon-rules.ps1` has to pass; the real books, pages and paths stay in `.ai_tmp/webtoon-data/`, never in the document.
- The processing mode has a tracked feature document at `docs/features/webtoon-processing/`: `README.md` for what the reader sees, `design.md` for the mechanism and the invariants, `rules.md` for the `W` register, `recurrences.md` for the defects that return, `decisions/` for why a rule changed. Its register ids are `W`; the slicing register uses `A`–`E`, `G`, `H` and `I` (there is no `F`), and the page-cut register uses `P`, `M`, `S`, `R`, `C`, `E`, `K`, `L`, `V` and `T`. An id is unique inside its own register file, so `R1` or `C1` naming a different case in another file is not a conflict, and a reference names its document.
- The floating surfaces have a tracked feature document at `docs/features/panels/`: `design.md` for the base panel, the anchors, the drag steps and the tool window, `rules.md` for the `X` register, `recurrences.md` for the defects that return, `decisions/` for why a rule changed. A change to how a panel is placed, stored or folded updates it.
- The orientation of a page that is not a webtoon slice has a tracked feature document at `docs/features/page-ops/`: `design.md` for the page map, the slice fallback and the two stores, `rules.md` for the `O` register, `recurrences.md` for the defects that return, `decisions/` for why the storage follows the display unit. A change to where a page's orientation is kept updates it.
- The recognition surfaces have a tracked feature document at `docs/features/ocr/`: `design.md` for the one recognizer, the upright unit and the note's trigger, `rules.md` for the `N` register, `recurrences.md` for the defects that return, `decisions/` for why the note reads the stored page. A change to what the note reads or when it appears updates it.
- The reader's chrome has a tracked feature document at `docs/features/reader-chrome/`: `design.md` for the page-name chain and the state of the go-to window, `rules.md` for the `F` register, `recurrences.md` for the defects that return, `decisions/` for why a rule changed. A change to what the page information names, or to how the go-to window opens or remembers, updates it.
- `docs/features/README.md` is the index of the feature documents: which feature owns which behaviour, which document owns which sentence, and the order a change is made in. A coverage token means one thing across the registers: `F:<slot>` is a test slot registered in a `slots:` section, `D:<nnnn>` is a decision record in that register's own `decisions/`, `C` needs a real-book corpus, `M` needs a human eye, and `-:<reason>` is deliberately unheld with the reason stated. `scripts/check-webtoon-rules.ps1` walks every register under `docs/features/`: it resolves `F:` and `D:`, rejects a duplicate id in one register, resolves the rule ids a `recurrences.md` names, and checks the version table the slicing `README.md` quotes. `scripts/install-git-hooks.ps1` puts it in `pre-commit` beside the local-path check, so a commit that breaks a register is stopped before it exists.
- A change to a webtoon behaviour starts as a row in the matching `rules.md` (id, behaviour, failure shape, source), then a failing fixture named by that row, then the implementation; `README.md`, `design.md`, the panel help, the reader's feature guide (`YACReader/feature_guide.cpp`) and the translations a new string needs land in the same commit. `scripts/check-webtoon-rules.ps1` and `scripts/check-local-paths.ps1` are both green before that commit.

## Database

One SQLite file per library, inside a hidden folder of the library root: YACReader Uni writes `<library>/.yacreaderunilibrary/library.ydb` and covers alongside it at `covers/<hash>.jpg`; an official YACReader writes the same layout under `.yacreaderlibrary` (`LibraryPaths`, `common/yacreader_global.h`, the single place that names either folder). Both names start with a dot, so the scanners, which never ask for `QDir::Hidden`, ignore each other's folder and the same comic folder can back one library of each version.

- A folder that only has `.yacreaderlibrary` is a library of the official version: adding it offers to copy the database, covers, `id` and `to_remove` into `.yacreaderunilibrary` (`DataBaseManagement::copyLibraryToOwnDataFolder`) and leaves the original untouched. Never upgrade or take over that folder in place. Resolve a library root through `LibraryPaths::libraryRootFromPath` instead of trimming a folder name from a path.

- `comic_info.hash` is the comic's identity: SHA-1 of the first 512 KB plus the file size (`YACReaderLibrary/library_creator.cpp:414`), and it names the cover file. `comic` rows are per-file disk entries (`parentId` → `folder`, `comicInfoId` → `comic_info`), so one hash can back several rows. Never treat `comic.id` as comic identity.
- Copying, moving or deleting a database must carry its SQLite sidecars `-journal`, `-wal` and `-shm` (`removeDatabaseUnit` / `moveDatabaseUnit` / `copyDatabaseUnit` in `data_base_management.cpp`). Copying only `.ydb` silently drops committed data.
- Migrations follow the existing shape of `DataBaseManagement::updateToCurrentVersion`: `LibraryMaintenanceLock` → `backupLibrary(BeforeUpgrade)` → `PRAGMA foreign_keys = OFF` outside the transaction → all DDL inside one transaction → write the new version. Do not add a parallel upgrade path.
- A new column also needs its version boundary added to the column matrix in `tests/database_migration_test/main.cpp` (7.0.0 → 9.16.0); that matrix is what keeps upgrades from historical libraries tested.
- `reading_list_entry` and `label_entry` enforce `CHECK(comic_info_id XOR placeholder_id)` with `ON DELETE RESTRICT` foreign keys: an entry is either a real comic or a placeholder.
- The reading history is derived, not stored: `comic_info.lastTimeOpened` orders it (`ComicItems::loadHistory`, `DBHelper::history`), the library writes that moment when it launches the reader, and the index on the column is what keeps the list cheap. A table of its own is only needed if a log of every opening (rather than the last one per comic) is ever wanted.
- Connections are named `<database path> + <thread id>`. Never share a `QSqlDatabase` across threads — obtain one per thread and `removeDatabase()` when done.
- Every `ComicModel` write resolves its database with `databasePathForRow(row)`. A single-library model answers the same path for every row; `UnifiedComicModel` answers the library of each row, so an edit groups the selection by library, writes each group in its own transaction and refreshes only those rows. A `comic_info` id is only unique inside one library: never match rows by id alone across libraries. Actions that still assume one database (metadata dialog, Comic Vine, covers, lists, files) stay refused by `UnifiedComicModel::supports()`.
- SQL is not centralised: `db_helper` holds most of it, but the models in `db/`, CBL and the server controllers query directly. Follow the module you are editing instead of introducing another layer.

## Versioning

- `VERSION` at the repo root is the only source of the app version; `common/version.h` is generated from it by CMake.
- **Do not touch `CHANGELOG.md` or `VERSION` during development.** Both belong to the release step, not to the branch that implements a feature: adding a `CHANGELOG.md` entry per change makes the file churn and forces rebases for work that may still be reworded or dropped, and a feature branch does not know which release will ship it. Leave them as they are while the work is being built and reviewed.
- When a release is actually being prepared on `unified_library`, choose the version then: bump `VERSION` and add its `## x.y.z` section at the top of `CHANGELOG.md` in the same step. CI extracts the release notes by that exact heading; no build number is invented locally.
- Releasing copies that tree instead of committing on `unified_library`: on `squash-release`, `git read-tree -u --reset unified_library`, one commit, then `git push origin squash-release squash-release:push-ci-release`. Run `scripts/check-local-paths.ps1 -All` on that tree before the push; the installed pre-push hook then rechecks the commits with `-Pushed`. `push-ci-release` mirrors `squash-release` and is the only branch that runs `.github/workflows/release-windows.yml`, which tags the commit `v<VERSION>` and publishes a prerelease.
- `DB_VERSION` (`common/yacreader_global.h`) is separate and moves only with a schema change.
  While a release is in development, every schema change bumps only the third component:
  `10.10.0` → `10.10.1` → `10.10.2`. The second component is not spent on development work,
  so the version users see never jumps just because the schema moved.
- At release, align `DB_VERSION` with the release that ships the schema. If that release moves
  the second component (e.g. `10.11.0`), set `DB_VERSION` to `10.11.0` and collapse the
  development steps into that one migration boundary, as `558b561c` did for `10.5.0`. If the
  release keeps the same second component, keep the third-digit value it already ships with.
  An app-only release that changes no schema keeps the value it has. The older boundaries
  (`10.5.0` for the reading-list tables, `10.7.0` for `removed_comic`) predate this rule.
  Never bump `DB_VERSION` just to keep it equal to `VERSION`: official 10.0.0 through 10.4.0
  all shipped `DB_VERSION 9.16.0`.

## Git

- `origin` is this project's private fork; `upstream` is `YACReader/yacreader` and is pinned with `pushurl=no_push` — never push to `upstream`.
- Upstream files are tracked as-is and modified only when necessary; keep them syncing with `upstream/develop` instead of parking local changes in them. Local divergence is concentrated in this file so it stays reviewable in one place (this is why `CLAUDE.md` is left untouched).
- The fork tracks upstream long term: keep `upstream/develop` mergeable by leaving upstream-owned trees alone — no drive-by refactors, renames or reformats, only the cross-cutting wiring a task needs. New fork-only code stays additive and localised so it can be dropped if upstream ships the same capability.
- `YACReaderLibrary/unified_library/` is the first such slice (unified browsing of every library as one list). It is an additive static library; upstream files only get the wiring it needs, marked `// unified-library:`.
- When a PR is sent upstream, the target branch is `develop`.
- **Work on the fork stays local: do not spend the GitHub Actions quota.** The quota is several separate allowances, and the small one is artifact storage, not the compute people usually blame:
  - **Artifact storage** is shared with GitHub Packages across the account, and only `actions/upload-artifact` draws from it — exactly what the release workflow adds: it uploads the portable zip and the installer with a short retention, so they clear themselves.
  - **Cache storage** is a separate, per-repository allowance.
  - **Compute** is the included runner minutes; a Windows runner is what a release spends.
  - Repository history and the files attached to a GitHub Release (`softprops/action-gh-release`) are **not** part of the artifact storage. Do not delete a release or rewrite history to "free up quota", and do not treat a binary in a branch as a storage decision.

  So pushing a feature branch costs nothing: `.github/workflows/build.yml` runs only on a push to `master`/`develop` or on a pull request, and `.github/workflows/release-windows.yml` only on a push to `push-ci-release` (or `workflow_dispatch`). Branches such as `viewing_experience` or `ocr-capture` start no workflow and are safe to push. Do not push `squash-release` or `push-ci-release`, do not open a pull request and do not use `workflow_dispatch` unless a release is being made on purpose. Verify locally instead: both build trees, `ctest`, and the translation targets (see Tests). When the quota matters, the CI result is not a gate that can be checked cheaply — say so instead of pushing to find out.
