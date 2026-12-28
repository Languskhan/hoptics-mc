# Third-party software

Hoptics-MC is MIT-licensed (see `LICENSE`). The firmware it builds also contains:

| Component | Licence | Used for |
|---|---|---|
| [MeshCore](https://github.com/meshcore-dev/MeshCore) (Ripple Radios and contributors) | MIT | The mesh, radio, companion protocol, repeater and room server. Fetched at build time at the commit in `MESHCORE_PIN`, with the small `patches/meshcore.patch` applied. |
| [LVGL](https://github.com/lvgl/lvgl) 9.6 | MIT | The user interface toolkit and its Montserrat fonts (SIL OFL 1.1). |
| [LovyanGFX](https://github.com/lovyan03/LovyanGFX) | FreeBSD (BSD-2-Clause) | Display drivers. |
| [Noto Emoji](https://github.com/googlefonts/noto-emoji) (Google) | SIL OFL 1.1 | The emoji in messages and names (`hoptics/ui/fonts`, licence alongside). |
| [UnifrakturMaguntia](https://fonts.google.com/specimen/UnifrakturMaguntia) (Peter Wiegel) | SIL OFL 1.1 | Hellfire's blackletter titles on the web pages (embedded in `hoptics/web/themes.js`). |
| [Grenze Gotisch](https://github.com/Omnibus-Type/Grenze-Gotisch) (Omnibus-Type) | SIL OFL 1.1 | Hail the Mesh's blackletter titles on the web pages (Bold, latin, embedded in `hoptics/web/themes.js`). |
| [Atkinson Hyperlegible](https://www.brailleinstitute.org/freefont/) (Braille Institute of America) | SIL OFL 1.1 | High Contrast's text on the web pages (Regular, latin, embedded in `hoptics/web/themes.js`). |
| [Press Start 2P](https://github.com/codeman38/PressStart2P) (codeman38) | SIL OFL 1.1 | 8-Bit Mesh's titles on the web pages (latin, embedded in `hoptics/web/themes.js`). |
| [PNGdec](https://github.com/bitbank2/PNGdec) 1.1.7 (Larry Bank) | Apache-2.0 | Decoding the street map's tiles. |
| [OpenStreetMap](https://www.openstreetmap.org/copyright) map data and tiles | ODbL / CC BY-SA | The street map, downloaded on the radio while it's in view; credited on the map. |
| [Leaflet](https://leafletjs.com) 1.9.4 (Volodymyr Agafonkin and contributors) | BSD-2-Clause | The live map on the M7, RC32, V4 and G2 dashboards, served by the node itself (`m7/web/vendor/leaflet`, licence alongside). |
| [RadioLib](https://github.com/jgromes/RadioLib), Arduino-ESP32, and MeshCore's own dependencies | MIT / LGPL-2.1 / Apache-2.0 | As pulled in by MeshCore. |

Hoptics Radio (`zero/radio`, the Cardputer Zero's MeshCore radio program) is built from MeshCore's companion code with
a Linux platform layer written for Hoptics, and links these, each fetched at a fixed commit (`zero/radio/build.sh`) and
shipped with its licence in the Zero's package (`licenses/`):

| Component | Licence | Used for |
|---|---|---|
| MeshCore, with `zero/radio/meshcore-linux.patch` (one line: clearing storage on Linux) | MIT | The companion radio itself. |
| [ed25519](https://github.com/orlp/ed25519) (Orson Peters), in MeshCore's `lib/` | zlib | Identity keys and signatures. |
| [RadioLib](https://github.com/jgromes/RadioLib) (Jan Gromeš) | MIT | The SX1262 driver. |
| [Crypto](https://github.com/rweather/arduinolibs) (Southern Storm Software) | MIT | AES, SHA-256/512 and Ed25519 checks. |
| [CayenneLPP](https://github.com/ElectronicCats/CayenneLPP) | MIT | Telemetry format. |
| [base64](https://github.com/Densaugeo/base64_arduino) (Densaugeo) | MIT | Channel keys. |
| [puff](https://github.com/madler/zlib/tree/develop/contrib/puff) (Mark Adler), in `hoptics/ui/map/puff/` | zlib | Unpacks the index inside a PMTiles map pack. Unmodified. |

The cap's wiring (SPI device, GPIO pins, power switch, antenna-switch expander and its registers) comes from public
documentation and other MIT-licensed Cardputer Zero projects: facts only, no code.

No code from Meshtastic, or Meshtastic device-ui (both GPL-3.0) is included. Hardware facts
(pin numbers, I2C addresses, key codes, the touch controller's register layout) were taken from public board
documentation and the boards' variant files in MeshCore and Meshtastic: facts only, no code.

The Hoptics visual design and the Hoptics UI code are by Brandon Lang (Bluffs), who also wrote them for
Hoptics MT (GPL-3.0); the copies here are licensed MIT by their author.

The web page themes Dracula, Nord, Tokyo Night and Catppuccin Mocha (`hoptics/web/themes.js`) use the colour
palettes published by the [Dracula](https://github.com/dracula/dracula-theme), [Nord](https://github.com/nordtheme/nord),
[Tokyo Night](https://github.com/enkia/tokyo-night-vscode-theme) and [Catppuccin](https://github.com/catppuccin/catppuccin)
projects (all MIT): colour values only. The chart set in `hoptics/web/charts.js` comes from Hoptics Scope, by the same author.
