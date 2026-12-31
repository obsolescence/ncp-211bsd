# Building the 2.11BSD disk image from source

`bsd211.dsk` is not a black box: it is the stock PiDP-11 2.11BSD disk
(`2.11BSD_rq.dsk`, patch 482) plus the changes listed below.
`development/work/testbed/build_image.py` does them for you: it boots a copy
of the stock disk on the `pdp11` simh and types the work at the 2.11BSD
console — the 2.11BSD's own compiler builds the kernel and the suite on the
machine itself.  This text is the companion to that script: what it does,
step by step, and why.

## You need

- the stock 2.11BSD disk: `2.11BSD_rq.dsk`, patch 482 — the PiDP-11 2.11BSD
  disk ([chasecovello/211bsd-pidp11](https://github.com/chasecovello/211bsd-pidp11),
  `2.11BSD_rq.dsk.xz`; or the PiDP-11 systems archive,
  obsolescence.dev/pidp11/systems.tar.gz)
- the simulators built: run `make` once (it also fetches the released disk
  images — harmless, the build does not use them)
- `tmux`

## Run it

    make stop        # the bed must be down: the build works on images/bsd211.dsk
    python3 development/work/testbed/build_image.py --base /path/to/2.11BSD_rq.dsk

Roughly 20-30 minutes — the kernel compile on the emulated PDP-11 is the
long part.  An existing `images/bsd211.dsk` is kept as
`images/bsd211.dsk.prebuild`.  Then `make start`.

## 1. The kernel — config NCP211

2.11BSD carries the ARPANET IMP drivers (the ACC LH-DH/11 interface, the
1822 IMP protocol) but ships them switched OFF: the stock configs have
`NACC 0, NIMP 0`.  The build derives a config with them on:

    cd /usr/src/sys/conf
    sed -e 's/^NACC.*/NACC 1/' -e 's/^NIMP.*/NIMP 1/' PIDP11 > NCP211
    ./config NCP211

then, in the generated `../NCP211`:

    cp ../PIDP11/Makefile Makefile     the PIDP11 overlay layout (lp.o and
                                       init_main.o moved into OV5; the freshly
                                       generated one does not link: "too big
                                       for type 431")
    sed '1s/$/ -DIMP/' Makefile        OPTS needs -DIMP (else schednetisr
                                       has no NETISR_IMP handler: no impintr)
    de.h:    #define NDE 0              no Ethernet on this host - it is what
    ether.h: #define NETHER 0           gets netnix's text under the 64K I space

and three source files are changed — the whole difference is
[`release/211bsd-kernel.patch`](211bsd-kernel.patch), five lines (two files
come from `development/work/kernel/`, the third is a one-line sed):

- `sys/netimp/if_imp.c`
  - `impnoops()` sends a 12-byte `struct imp_leader` (not `control_leader`)
    with `dl_link = 0` — the H316's long→short leader converter needs the
    full long leader before it will convert; and the IMP's NOP is a NOP
    (type 4), not a control message
  - `impinput()` drops the IMP's fake-host statistics reports
    (`il_host >= 252`, i.e. hosts 252-255) instead of queueing them
- `sys/pdpif/if_acc.c` — `accrint()` passes `sc->acc_if`, not
  `&sc->acc_if`, to `if_rubaget()`: a 2.11BSD bug (the address of the
  pointer where the `struct ifnet *` is expected), which made the source
  address of every received message garbage
- `sys/sys/sys_net.c` — the ACC entry in the `ubdinit[]` table has CSR
  address 0; the ACC LH-DH/11 sits at 0167600 (the device the simh
  `pdp11_imp` emulates).  At 0 the first `ifconfig imp0` runs accinit
  against netnix data address 0: "Unexpected net trap (0) ... panic: net
  crashed".  One line: `(caddr_t)0000000` → `(caddr_t)0167600`.

Then:

    make clean; make; make install; reboot

`/unix` and `/netnix` must come from the same build (netbind pairs their
symbol tables); `make install` replaces both and leaves `unix.orig` /
`netnix.orig` as the old pair.

## 2. The userland — the NCP suite

`development/work/bsd211-src/` goes into `/usr/src`:

    ncpd2.c  ncpc.c  ftp.c  sndmsg.c  teld.c  ftpd.c  Makefile
    netstart   NCP-SUITE.txt

    cd /usr/src
    make              # -> ncpd2  ncpc  ftp  sndmsg  teld  ftpd
    chmod +x netstart
    /etc/rc.local     # the hook that runs /usr/src/netstart at boot
                      # (the stock file is kept as /etc/rc.local.orig)

With that the machine starts on its own: `ifconfig imp0 10.0.0.41`, then
`ncpd2`, `teld`, `ftpd` from `/etc/rc.local` at every boot.

## 3. The root password

`passwd` sets root's password to `Secret99` — the one the documentation and
`start.py` use (the stock disk has no root password).

## Everything else is stock 2.11BSD

Nothing else was touched: not libc, not headers, not the other commands.

## Doing it by hand

The same steps work interactively.  Differences to mind: the two edited
driver files are in `development/work/kernel/` (`if_imp.c` →
`/usr/src/sys/netimp/`, `if_acc.c` → `/usr/src/sys/pdpif/`; or apply
`release/211bsd-kernel.patch` with `patch -p1` from `/usr/src` if your
2.11BSD has patch), the suite sources are in
`development/work/bsd211-src/`, and `/etc/rc.local` gets the hook from
`bsd211-src/rc.local`.

## Notes

- The from-source image is functionally identical to the download, but not
  byte-identical: the kernel's version string carries the build date, wtmp
  records differ, and so on.
- The working disk carries a leftover no-op in `if_acc.c` (`int accnordy =
  0;` plus three uses, from an experiment); the clean `if_acc.c` in
  `development/work/kernel/` does not have it — it makes no difference.
- `build_image.py` drives the console through the tb.py tmux session
  (development/work/testbed); it is the same machinery `make start` uses.
