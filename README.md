<p align="center"><img src="voxalist%20logo/1.png" width="220" alt="Voxalist"></p>

# Voxalist

A vocal chain in one plugin: a rack of up to 15 slots, each holding an EQ, compressor, de-esser, gate or saturator,
in any order. Every module is voiced for vocals and measured against a reference unit or plugin.
AU, VST3 and Standalone for macOS 13+ (Apple silicon and Intel).

## Modules

| Menu | Module | What it does |
|---|---|---|
| EQ & Tone | EQ | Parametric EQ with a live analyser, band solo and high / low cuts |
| | Dynamic EQ | Three bands that only move when their band gets loud |
| | Tone | Four-band vocal tone shaper: low weight, body / mud, presence, and a 10 / 20 / 40 kHz air shelf |
| | EQ 1A | Passive program EQ in the classic 1A style, VINTAGE and MODERN voicings |
| | EQ 73 | Class-A preamp + EQ in the classic 73 style, VNTG and BTQ voicings |
| Filter | Gate | Vocal gate / expander with Classic, Clean and Vocal styles and lookahead |
| | De-Esser | Wide, Shelf or Bell de-essing with lookahead |
| Compressors | Comp | Clean digital compressor |
| | VCA 160 | Fast VCA compressor in the 160 style |
| | Bus Comp | Bus-style VCA glue compressor |
| | FET 76 | FET limiting amplifier, Blue and Black revisions |
| | Opto 2A / Opto 3A | Optical levelling amplifiers |
| | Dynamix | Upward and downward compression in one pair of faders |
| | Rider | Rides the vocal toward a target level before the compressors |
| | Rebirth | Vocal compressor with gate and output ceiling |
| Saturation | Saturation | Tube, Iron and Tape colours, Drive / Tone / Sib Safe / Mix |

## Rack features

- 15 slots: drag a card to move it along the rack, or insert a module between two cards
- Oversampling 1x / 2x / 4x (Saturation always runs at 2x or more)
- Internal or external sidechain, global Mix, MUTE, safety ceiling
- 22 factory presets in 6 categories, user presets and shareable `.vxpreset` files
- A/B, undo / redo, AUTO gain match (listens and sets the output so bypass and processed match)

## Building

Needs macOS 13+, Xcode command line tools and CMake 3.22+. JUCE 9.0.1 is fetched by CMake (a local checkout in a
sibling `../Threadline` or `../Rockalizer` build is reused when present).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target Voxalist_Standalone -j8
cmake --build build --target Voxalist_VST3 -j8
cmake --build build --target Voxalist_AU -j8
```

The plugins are copied to `~/Library/Audio/Plug-Ins` after each build (`-DVOXALIST_COPY_PLUGIN_AFTER_BUILD=OFF` to
skip). The version lives in `CMakeLists.txt` (`project(Voxalist VERSION ...)`).

## Tests

```sh
cmake --build build --target VoxalistValidation -j8
./build/VoxalistValidation_artefacts/Release/VoxalistValidation
auval -strict -v aufx Vxlt Nath
```

`VoxalistValidation` checks every module against its measured reference (response, levels, harmonics, timing),
plus rack behaviour: latency alignment, automation without clicks, sample rates and block sizes, no heap
allocation on the audio thread.

## Installer

```sh
./Installer/build_installer.sh        # -> dist/Voxalist-<version>-Installer.pkg (universal, AU / VST3 / App choices)
```

Bundles are ad-hoc signed unless `CODESIGN_IDENTITY` (Developer ID Application), `INSTALLER_SIGN_IDENTITY`
(Developer ID Installer) and `NOTARY_PROFILE` (a `notarytool` keychain profile) are set.

## Repository

| Path | Contents |
|---|---|
| `Source/` | Processor, editor, presets; `DSP/` modules and rack engine; `UI/` cards, look and feel |
| `Tests/` | `VoxalistValidation` |
| `Tools/*Reference/` | Measurement and fitting kits, one per module family; each has a README with the method and results |
| `RESEARCH.md` | Design notes |
| `THIRD_PARTY_NOTICES.md` | Third-party sources and licences |
