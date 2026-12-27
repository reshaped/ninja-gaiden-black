<div align="center">
  <img src=".github/logo.svg" alt="Ninja Gaiden Black" width="180">
  <h1>ninja gaiden black</h1>
  <p>
    A complete matching decompilation of <em>Ninja Gaiden Black</em> for the original Xbox<br>
    and a native Mac port for Apple silicon
  </p>
  <p>
    <a href="#play-on-a-mac">Play on a Mac</a> ·
    <a href="#build">Xbox build</a> ·
    <a href="#guides">Guides</a> ·
    <a href="CONTRIBUTING.md">Contributing</a>
  </p>
  <p>
    <a href="#matching"><img src="https://img.shields.io/badge/matching-100%25-brightgreen" alt="100% matching"></a>
    <a href="#license"><img src="https://img.shields.io/badge/tools%20%26%20port-MIT-blue" alt="Tools &amp; Mac port: MIT"></a>
    <img src="https://img.shields.io/badge/Visual_C%2B%2B-7.1-informational" alt="Visual C++ 7.1">
    <img src="https://img.shields.io/badge/platforms-Xbox%20%7C%20macOS-orange" alt="Platforms: Xbox | macOS">
  </p>
</div>

We rebuilt the North American release and all of its SDK libraries from source.

*Ninja Gaiden Black* uses link-time code generation (LTCG), so Visual C++ 7.1 gets to optimize the whole game at once. Move one file two places up the link order and the compiler picks a different register in another file.

**We matched all 10,417 named functions at their original addresses in a single link.** All 16 sections of `default.xbe` match the disc byte for byte.

This is an unofficial, source-only project. You’ll need your own North American Xbox disc to play.

## Play on a Mac

The Mac port runs the game natively on Apple silicon and draws it in **16:9** with Metal. You can switch to 4:3, skip cutscenes on your first playthrough and try Flash Step, an optional move that puts Ryu behind an enemy.

You’ll need macOS 15 or later, the Xcode command line tools and [Homebrew](https://brew.sh). Run the following commands from the root of this repository.

```sh
brew install cmake ninja boost
```

<details>
<summary>Extract a disc image (6 GB)</summary>

Use [extract-xiso](https://github.com/XboxDev/extract-xiso) to unpack your image into `~/Games/NGB/disc`.

```sh
git clone https://github.com/XboxDev/extract-xiso build/extract-xiso
cmake -S build/extract-xiso -B build/extract-xiso/build
cmake --build build/extract-xiso/build
mkdir -p "$HOME/Games/NGB/disc"
build/extract-xiso/build/extract-xiso -d "$HOME/Games/NGB/disc" "/path/to/disc.iso"
```

</details>

Set `NGB_DISC_ROOT` to the folder containing `default.xbe` and the rest of the disc. Keep it outside the repository. The game reads from it while you play, and `make clean` deletes `build/`.

```sh
cmake -S native -B build/source-release -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_COMPILE_WARNING_AS_ERROR=OFF \
    -DCMAKE_PREFIX_PATH="$(brew --prefix boost)" \
    -DNGB_DISC_ROOT="$HOME/Games/NGB/disc"
cmake --build build/source-release --target ngb_app
open build/source-release/NGB.app
```

You *can* play with a keyboard, but the game’s hard enough already. We recommend an Xbox controller over Bluetooth or USB.

The [Mac guide](native/PLAYING.md#keys-and-controllers) covers controls, saves, display options and Flash Step.

> [!IMPORTANT]
> Do not redistribute NGB.app. It contains copyrighted game data and artwork from your disc.

## Build

To rebuild the Xbox executable, run these commands on **x86-64 Linux** with `default.xbe` from your North American disc. On Ubuntu 24.04, install `lld` and run `export LDFLAGS=-fuse-ld=lld` first.

```sh
make setup XBE=/path/to/default.xbe
make -j8
```

Setup verifies your copy and saves it in `orig/`. The first build downloads Visual C++ 7.1 and builds [wibo](https://github.com/decompals/wibo) to run it.

You’ll find the rebuilt executable at `build/default.xbe`. Every byte matches the disc except the 256-byte RSA signature, which the build leaves blank.

Without a disc, `make -j8 check` builds with placeholder data and checks the result against recorded hashes.

### Requirements

Use GNU Make 4.3 or later, Python 3.11 or later with `venv`, `sha256sum`, `cmp`, `curl` and `tar`. Building wibo also requires CMake, Ninja, Git and a C++ compiler. Choose a checkout path without spaces.

### Matching

| North American `default.xbe` | Bytes in memory |
|---|---:|
| 10,417 named functions | 3,835,090 |
| Other code, data and padding | 699,426 |
| Zero-filled memory | 9,841,208 |
| **All 16 sections** | **14,375,724** |

The 16 sections take up 4,534,516 bytes on disc. The Xbox loader fills the rest with zeros. About 12% of the stored bytes come from your copy of the game, including tables, text and images.

We used the original addresses to order the code and data and chose three linker inputs to [reproduce the XBE header](TOOLCHAIN.md#matching-the-header). We haven’t tested the rebuilt executable on Xbox hardware.

## Guides

| Guide | Contents |
|---|---|
| [Contributing](CONTRIBUTING.md) | Pull requests, checks and source style |
| [Game engine](ENGINE.md) | How the Xbox game handles input, chooses moves and draws a frame |
| [Mac port](native/README.md) | Metal renderer, platform code and tests |
| [Toolchain](TOOLCHAIN.md) | Visual C++ 7.1, link order and byte comparisons |
| [Source tags](TAGS.md) | Assembly, compiler workarounds and bugs in the original game |

## Acknowledgements

- [decompals](https://github.com/decompals) for wibo.
- [OmniBlade](https://github.com/OmniBlade/decomp.me) for the Visual C++ archive used by [decomp.me](https://decomp.me).
- [AMD](native/THIRD_PARTY_NOTICES) for the FidelityFX Super Resolution 1 filter weights used by the Mac port.
- Special thanks to the folks at [Motor](https://motor.dev/) for [Amp](https://amp.motor.dev/). We used it throughout the project.

## License

The [MIT license](tools/LICENSE) covers our original work in `Makefile`, `config/compilers.mk`, `.github/`, `tools/`, `tests/` and [`native/`](native/LICENSE), except where a file carries its own notice.

We grant no license for the rest of the repository. This includes the reconstructed game in `src/`, the libraries and runtime in `sdk/`, `native/content/layout.h` and game declarations repeated in tests.

This project isn’t affiliated with or endorsed by the game’s publisher.
