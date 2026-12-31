# simh/ — the simulator patches

The test bed needs two simulators from Open SIMH:

- **pdp11-imp** — the PDP-11 with the ACC LH-DH/11 IMP interface device
  (John D. Bruner's `pdp11_imp.c` plus the fixes below).  Both PDP-11 hosts
  (the Unix V6 and the 2.11BSD) run on it.
- **h316** — the H316 IMP simulator (the arpanet-zoo's version: the UDP host
  link, the ready line, the NCC devices).  Two instances: IMP 40 and IMP 41.

`make` at the repo root (development/work/testbed/setup.py) does the build:
downloads the Open SIMH source at the pinned commit and applies these
patches:

    pdp11-ii.patch      the zoo's II IMP interface device (PDP11/pdp11_ii.c) — apply first
    pdp11-imp.patch     the ACC LH-DH/11 IMP device (PDP11/pdp11_imp.c), the
                        64-interrupt port, imp_swab, the multi-datagram fix
    h316-zoo.patch      the arpanet-zoo's H316 IMP simulator state (the IMP side)

By hand, the same thing:

    git clone https://github.com/open-simh/simh simh
    cd simh
    git checkout 87eb7d5e96f9ce0ee6ac183e20160e5c486b0712
    git apply ../pdp11-ii.patch ../pdp11-imp.patch ../h316-zoo.patch
    make pdp11 TESTS=0      # -> BIN/pdp11
    make h316 TESTS=0       # -> BIN/h316

Provenance: same patch set as ncp-unix-v6/release/simh.  Open SIMH:
<https://github.com/open-simh/simh>, commit
`87eb7d5e96f9ce0ee6ac183e20160e5c486b0712` (2026-07-15), MIT licence
(`LICENSE.open-simh.txt`).  `pdp11_imp.c` is John D. Bruner's device
(github.com/jdbruner/simh branch `ncp`), with the IMP-ready poll, the byte
swap and the fragment fix.  The patches come from the arpanet-zoo work tree.
