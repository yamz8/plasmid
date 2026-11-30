---
name: plasmid
description: |
  Read plasmid and other DNA sequence files (GenBank .gb/.gbk, SnapGene .dna,
  FASTA), list their features and restriction sites, and draw circular or
  linear plasmid maps as SVG or PNG for papers and slides. Use for any request
  to inspect a plasmid, find where enzymes cut, check a sequence file, or make
  a plasmid map.
---

# Plasmid

`plasmid` reads one GenBank, SnapGene or FASTA file and draws a clean map of it. No
command needs a display. Every command takes `--json`, exits 0 on success and
1 on failure, and writes errors to stderr.

## Commands

- `plasmid check <file> --json` parses the file and lists the name, length,
  topology, every feature (type, label, 1-based start and end, strand,
  GenBank location, qualifiers) and every problem with its line. Run it first
  on any file you did not write, and after you edit one.
- `plasmid sites <file> --json` lists where each built-in enzyme cuts.
  Narrow it with `--enzymes EcoRI,BamHI` or `--single-cutters`.
  `plasmid sites --list` prints the enzymes and their recognition sites.
  A cut `position` is the number of top-strand bases before the cut, so
  EcoRI at GAATTC starting on base 396 reports 396.
- `plasmid render <file> <out.svg|out.png> --json` draws the map. By default
  it labels the enzymes that cut once; `--all-cutters` shows every site,
  `--enzymes` picks which, `--no-sites` shows none. `--linear` draws the
  linear view, `--rotation 90` turns a circle, `--width` sets PNG pixels.
  Look at the PNG to check the result before handing it over.

## Editing a file

GenBank is plain text: edit features under `FEATURES` with your ordinary
tools, then run `plasmid check`. Keep locations 1-based and inclusive
(`120..980`, `complement(1..200)`, `join(2500..2686,1..100)` across the
origin). Colors are `/ApEinfo_fwdcolor="#4a7fc1"` qualifiers. Never change
the bases under `ORIGIN` unless asked, and write to a new file rather than
over the person's original.

## Working with the person

`plasmid open <file>` opens the map window on their desktop; it needs their
display, so do not wait on it.
