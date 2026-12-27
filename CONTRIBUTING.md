# Contributing

Contributions are welcome!

Send pull requests against `main`, with one change per commit. Tell us what changed and how you tested it. For a gameplay fix, include the chapter and how to reproduce the bug.

If you’re unsure how to approach a change, open an issue or a draft pull request.

## Checks

These checks run on x86-64 Linux without a disc.

```sh
make test       # tools and gameplay
make lint       # source style and formatting
make -j8 check  # build with placeholder data and verify the hashes
```

<details>
<summary>Tests and lint on macOS</summary>

```sh
brew install make python
gmake test
python3 -m venv build/format
build/format/bin/pip install clang-format==22.1.8
gmake lint CLANG_FORMAT=build/format/bin/clang-format
```

Leave `make check` to CI.

</details>

| Change | Additional checks with your disc |
|---|---|
| Xbox code, tables or build tools | Run [`make`](README.md#build) to check the whole executable. |
| Mac port (`native/`) | Run the [Mac tests](native/README.md#build-and-test) and build `ngb_app`. |

## Source style

When renaming a field, point to the code that writes it and the code that reads it. Even a rename can change the compiler’s output in another file.

Write `//` comments in lowercase without a final period. Keep them within 80 columns. Use `/* ... */` inside continued macros.

If you simplify a function, check that it still matches before removing an [`@hack` tag](TAGS.md#hacks).

## Data from the game

Keep disc files and extracted values out of Git. [Declare the type](TOOLCHAIN.md#data-from-the-game) and let the build read the data from the disc.

Never upload anything built or captured with a disc to an issue, pull request or CI job. This includes binaries, generated tables, saves, screenshots, recordings and test logs.

Before each push, check your commits against `orig/default.xbe`. Use the second command if you’ve extracted the full disc. It checks the other files too.

```sh
python3 tools/leaks.py origin/main..HEAD
python3 tools/leaks.py --disc /path/to/extracted/disc origin/main..HEAD
```

`make setup` supplies `orig/default.xbe`. On a Mac, install Python 3.11 or later with `brew install python` and copy `default.xbe` into `orig/`. Both commands skip the executable if it’s missing, so look for “the executable” in the last line.

Review anything you copied by hand. [The script](tools/leaks.py) can miss short strings and altered values. Remove any disc data from the commit that introduced it before you push.

---

By sending a pull request, you dedicate whatever rights you hold in your change to the public domain under [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/).
