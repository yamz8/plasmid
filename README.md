# Plasmid

Open a plasmid sequence and draw a clean circular map you can export for papers
and slides.

![Plasmid showing pUC19 with its single-cutter restriction sites](docs/screenshot.png)

Plasmid reads GenBank (`.gb`, `.gbk`), SnapGene (`.dna`) and FASTA files, and draws features as
arcs with arrows for their strand, the name and length in the middle, a ruler
ring of positions, and restriction sites as labeled lines outside the ring.
Labels move apart so none overlap. The map on screen and the exported SVG or
PNG come from the same C++ painter, so what you export is exactly what you see.

| Circular | Linear |
| --- | --- |
| ![pUC19 circular map](docs/pUC19.svg) | ![pUC19 linear map](docs/pUC19-linear.svg) |

## What it does

- **Opens** GenBank, SnapGene (`.dna`) and FASTA through the desktop's file chooser, or by
  dropping a file on the window. Features with any location GenBank allows
  are read, including `join(2500..2686,1..100)` across the origin,
  `complement(...)`, partial `<1..>200` ends and single bases, and those
  location texts are written back unchanged until you edit the range. Problems are
  reported in the window with their line number. The empty window lists the
  last nine files you opened, and has the pUC19 example one click away.
  `T` marks the sequence circular or linear when the file did not say.
- **Restriction sites** for 45 common enzymes (EcoRI, BamHI, HindIII, NotI,
  XhoI, BsaI, ...), found on both strands and across the origin. Show single
  cutters only, or every site, and switch enzymes on and off in the list,
  where those that cut once come first and those that don't cut at all last.
- **Click a feature** for its start, end, strand, length and qualifiers.
  Hovering highlights it.
- **Sequence strip** below the map shows both strands around the cursor, with
  the features under them. **Search** for a motif or primer on both strands,
  with IUPAC codes such as `N`, `R` and `Y`.
- **Add, edit, recolor and delete** features, with undo and redo. Colors are
  saved as ApE color qualifiers, which ApE and other editors read.
- **Saves** GenBank atomically. The first save asks for a file name and
  suggests a new one beside the original, so the source is replaced only when
  you choose it in Save As.
- **Exports** SVG or PNG (3000 px wide) on white, without the screen's
  selection marks.
- **Circular or linear** view. Primers are drawn as thin barbed arrows, so
  they stand apart from the features they prime.

It follows the Omarchy theme live, light or dark, including the accent and
window rounding, and the language picked under Setup > Language (English,
Danish, German, French and Spanish so far).

## Keys

| Key | Action |
| --- | --- |
| `Ctrl+O` | Open a GenBank, SnapGene or FASTA file |
| `1` … `9` | Open a recent file, from the empty window |
| `Space` | Switch between circular and linear view |
| `T` | Mark the sequence circular or linear |
| `E` | Show or hide the enzyme list |
| `/` | Search for a motif or primer |
| `Enter` / `Shift+Enter` | Next or previous match while searching |
| `←` `→` | Rotate the map |
| `↑` `↓` | Select the previous or next feature |
| `Shift+←` `→` | Move the cursor one base |
| `Ctrl+←` `→` | Move the cursor ten bases |
| `A` | Add a feature under the pointer, or at the cursor |
| `Enter` | Edit the selected feature |
| `Delete` | Delete the selected feature |
| `S` | Show or hide the sequence strip |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / redo |
| `Ctrl+S` | Save as GenBank |
| `Ctrl+Shift+S` | Save as a new file |
| `Ctrl+E` | Export the map as SVG or PNG |
| `Esc` | Clear the selection or close the search |
| `?` | Show every shortcut |
| `Q` | Quit, asking first when there are unsaved changes |

The mouse wheel rotates a circular map, and double-clicking a feature edits it.

## Command line

Every command runs without a display, takes `--json`, and exits 0 on success
or 1 on failure, with errors on stderr.

```sh
plasmid open [file]                         # the window
plasmid check pUC19.gb --json               # parse; list features and problems
plasmid sites pUC19.gb --enzymes EcoRI,BamHI --json
plasmid sites pUC19.gb --single-cutters
plasmid render pUC19.gb map.svg --json      # or map.png, --linear, --all-cutters
plasmid skill install                       # install the agent skill
```

A cut position is the number of top-strand bases before the cut, so EcoRI on
the `GAATTC` that starts at base 396 reports 396. `plasmid skill install`
copies a short skill for coding agents to `~/.agents/skills/plasmid` and links
it into `~/.claude/skills`.

## Building

Plasmid is C++17 and Qt Quick, built with `qmake6` and `make`.

```sh
bin/build      # build/plasmid
bin/test       # the Qt Test suite, offscreen
bin/install    # builds and installs the Arch package, so it shows in the launcher
build/plasmid open examples/pUC19.gb
```

`examples/pUC19.gb` is the pUC19 cloning vector (GenBank L09137;
Yanisch-Perron, Vieira and Messing, Gene 33:103–119, 1985), annotated with
its usual features.

## License

MIT. The theme, translator, portal file picker and command line follow
Omarchy's own apps, Omacut, Monologue and Hype, by David Heinemeier Hansson.
