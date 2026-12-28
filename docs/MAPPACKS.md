# Map packs: the whole map on your card, no Wi-Fi

Hoptics draws its map from OpenStreetMap tiles. Normally it fetches the tiles for wherever you are looking, over
Wi-Fi, and keeps them so that area still draws later with Wi-Fi off. That is fine at home and no use at all on a
ridge with no signal.

A **map pack** fixes that. It is one file holding a whole region's tiles. Put it on the microSD card and the map
works everywhere in that region, with Wi-Fi off, for good. Nothing is downloaded and nothing is fetched while you
are out.

**Status: beta.** Please report problems in the Hoptics Discord.

| Board | Card | How a pack gets on it |
|---|---|---|
| T-Deck Plus | removable | card reader on a computer |
| Heltec V4-R8 Kit V2 | removable | card reader on a computer |
| ThinkNode M9 | **built in** | the web page's **Files** tab, over Wi-Fi |
| Cardputer Zero | removable | card reader, into its tiles folder |

The card must be **FAT32**, any size. The bare Heltec boards, the RC32 and the Station G2 have no card, so no
packs; they still fetch and keep tiles over Wi-Fi as before.

Which route you have decides how big a pack is sensible, so it is worth reading the next section before you
download one.

## Getting a pack

Packs are in **PMTiles** format (`.pmtiles`). You do not have to make one: there are ready-made bundles, rebuilt
monthly, for US states, Canada, Europe and the whole world.

- **Ready-made:** <https://download.tiles.coalition.space/bundles> — pick your area, download the `.pmtiles` file.
  A US state is a few hundred MB and goes down to street level. The whole world is much smaller but stops further
  out, so towns show and streets do not.
- **Your own area:** <https://download.tiles.coalition.space> — draw a box on the map, choose how far in you want
  to go, and it builds the file.

Pick the zoom range with your card, and your way of loading it, in mind. Each level closer in is roughly four
times the size of the one before, so "the whole US at street level" is tens of gigabytes while one state is a few
hundred megabytes and one county at street level is tens of megabytes. On a board whose card is built in, that
difference is the difference between minutes and an afternoon.

> ℹ️ Please don't bulk-download tiles from OpenStreetMap's own servers to build a pack. Their terms forbid it, and
> it is the reason Hoptics only ever fetches the tiles for the view you are looking at. The links above serve
> packs built for this purpose.

## Putting it on the card

The card must be **FAT32**. Cards over 32 GB are usually sold formatted exFAT, which Hoptics cannot read — format
those as FAT32 first. (Windows hides FAT32 for large cards in the normal format dialog; a tool such as
`Rufus`, or `mkfs.vfat -F 32` on Linux, will do it.)

The file goes in any one of these places, under any name ending in `.pmtiles`:

```
/alabama.pmtiles                       <- simplest: straight on the card
/maps/alabama.pmtiles
/maps/alabama/alabama.pmtiles          <- how the ready-made bundles are laid out
```

**One pack at a time.** If there is more than one `.pmtiles` on the card, Hoptics uses the first it finds. Keep
the one you want and move the rest off.

### A removable card: T-Deck Plus, Heltec V4-R8 Kit V2

Switch the radio off, take the card out, copy the file across on a computer, put it back, switch on. Any size of
pack is fine this way, because the copying happens at the card reader's speed and not the radio's.

### A built-in card: ThinkNode M9

The M9's card cannot come out, so the pack goes over Wi-Fi: the radio's web page, **Files** tab, **Upload**, into
the top folder or into `maps/`. Then restart the radio.

⚠️ **Size the pack for this.** The card bus runs at 4 MHz at best, which is an absolute ceiling of about
500 KB a second before HTTPS and the radio's own work are taken off it — so the real rate is lower, and a
state-sized pack of a few hundred MB is a long sit. A box drawn round the area you actually travel, at the zoom
you actually need, is usually tens of MB and goes on in minutes.

Upload a small pack first and time it: that gives you a rate to multiply, which beats any estimate here. If the
upload is interrupted the part-written file is removed, so you start that file again rather than ending up with a
broken one.

If the device log shows a line like `sd: answered at 1000 kHz`, the card did not come up at full speed and
everything above will be several times slower again.

### Cardputer Zero

Its card is removable and it reads tiles from a folder rather than the card's root. With the card in a reader,
copy the pack to the `tiles` folder inside its data directory — on a standard install that is:

```
/var/lib/hoptics-zero/tiles/alabama.pmtiles
```

`maps/` and `maps/<folder>/` under there work too. Restart Hoptics Zero afterwards.

## How you know it worked

Open the map. Along the bottom, above the scale bar, you will see the pack's name and the zoom levels it holds:

```
alabama  z0-15
```

Settings shows the same above the saved-tile line. If something is wrong, that same line says so in amber
instead, in a few words — `Map pack: damaged index`, `Map pack: unsupported tile format`, `Map pack: not enough
memory`. The device log has the longer version.

If you see nothing at all about a pack, the card itself was not read. Check Settings: it will say there is no
microSD card, which on a big card almost always means it is still exFAT. On the M9, whose card is built in and
always there, that line means the card did not mount at all — worth reporting.

## What changes when a pack is in use

- **The map works with Wi-Fi off,** anywhere in the pack's area.
- **Zooming stops at the pack's own levels** while you have no Wi-Fi, instead of running on into empty squares.
  Try to go past and it says so. With Wi-Fi on, the limit lifts, because the missing levels can be fetched.
- **Outside the pack's area** the line reads `<name> doesn't cover here`, and the zoom is not held back, since the
  pack has nothing there at any level.
- **Tiles you fetched over Wi-Fi still work** and fill in around the pack. The pack is tried first.

## Why one file instead of a folder of tiles

A region at street level is millions of tiny files. On a FAT card that is slow to copy, slow to search, and each
file wastes most of a cluster. One file avoids all of it, and the ready-made bundles come that way.

The index inside the pack is unpacked once when the map opens and the last part used is kept, so panning around
costs no extra work. The tiles themselves are ordinary PNGs, drawn by the same code as any other tile.

## If a pack will not load

| The line says | What it means |
|---|---|
| `not a map pack` | the file is not PMTiles, or is damaged at the very start |
| `unsupported version` | made for a newer PMTiles version than this firmware reads |
| `unsupported tile format` | it holds vector tiles, or compressed tiles; Hoptics draws PNG and JPEG |
| `damaged header` / `damaged index` | the file is corrupt — download it again, and check the card |
| `index can't be unpacked` | this build has no unpacker; please report it |
| `not enough memory` | this board has no spare PSRAM for the index; use folder tiles instead |
| nothing at all | the card was not read: not FAT32, not seated, or no slot on this board |

Whatever the file on the card contains, it is treated as hostile: a damaged or hand-edited pack is refused, never
followed. If a pack ever makes a radio behave oddly, that is a bug worth reporting.
