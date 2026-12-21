# Page operations - testing

A page-orientation change is not finished until three gates agree.

| Gate | Question | Cost |
| --- | --- | --- |
| Fixtures (`ctest`) | does each named rule still hold, and does the suite pass | seconds |
| Migration | does an old library open with the new table | seconds |
| Reader | does the page come back turned, and does a spread stay whole | one session |

## 1. Fixtures

```
ctest --test-dir build-debug -R "page_transform_store_test|database_migration_test" --output-on-failure
```

- `page_transform_store_test` holds the two stores: the JSON file of a comic
  opened on its own, the `page_transform` rows of a library comic, the file that
  moves into the database, and the empty map that forgets the book.
- `database_migration_test` holds the schema boundary: a 10.10.4 library gains
  `page_transform` in the same migration as every other step, and a new library
  and an upgraded one have the same schema.

`main_window_viewer_test` holds the reader-level case:

- `aPageMangaKeepsItsOrientationWithTheBook` opens a page manga, turns it,
  finds the row in the store, opens the same file in a new window and finds the
  page turned, then turns it upright and finds the store empty.
- `webtoonSliceKeysTurnTheSlice` and the whole-page tests keep the slice route
  on the webtoon state.

## 2. The migration

```
ctest --test-dir build-debug -R database_migration_test --output-on-failure
```

The suite creates a library at 10.10.4, upgrades it to `DB_VERSION`, and
compares the schema with a fresh library. A new column or table belongs in the
same list as `cut_plan` and `webtoon_state`.

## 3. The reader

- open a page manga, turn page 3, leave the book and open it again: page 3 is
  turned, the others are not;
- the same with a spread: both halves are turned, and the pair is not clipped
  into one turned half;
- with a library comic, replace the file: the orientation stays, because the row
  is keyed by `comic_info`;
- open a webtoon, turn a slice, save, re-cut: the slice mark is still there;
- turn a page, then turn it upright: the next opening shows it as drawn.

The eye check is only needed when the transform is applied to the wrong unit
(a spread half turned, a slice turned twice). The store and the migration do
not need it.
