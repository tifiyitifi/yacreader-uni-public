# OpenCC dictionaries

The OCR panel's Simplified/Traditional conversion uses the OpenCC dictionary
files in this directory:

- `STCharacters.txt`
- `STPhrases.txt`
- `TSCharacters.txt`
- `TSPhrases.txt`

They are the unmodified OpenCC dictionary sources, fetched from
<https://github.com/BYVoid/OpenCC/tree/master/data/dictionary> on 2026-11-07.
The license is Apache-2.0; see `LICENSE`.

The reader parses these text files lazily at runtime and performs longest-match
phrase conversion itself, so OpenCC is not linked as a native library. The
files are copied to `<app>/ocr/opencc` by the same POST_BUILD step that copies
the OCR runtime.
