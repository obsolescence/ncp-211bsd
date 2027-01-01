# ncp-211bsd — the release

Everything needed to run a 2.11BSD PDP-11 with the NCP (ARPANET 1822) suite
next to a Unix V6 "Network Unix" host.

## Quick start

    make           # the disk images (obsolescence.dev) + the simulators
    make start     # boot the V6, the two IMPs and the 2.11BSD; shows the
                   # Unix V6 console (left) and the 2.11BSD console (right)
    make stop      # shut it down again

Needs `python3`, a C compiler and `make` — no tmux.  In the view: **TAB**
switches the keyboard between the two consoles, **Ctrl-Q** stops the test bed.
The first `make` downloads ~50 MB (disk images) and the open-simh source and
builds two simulators — a few minutes.  Later `make` runs do nothing.

## What is here

    images.txt             the two disk images: URL (obsolescence.dev/pidp11/) + sha256
    simh/                  the simulator patches (pdp11-imp, h316) and the build recipe
    BUILD-DISK.md          how the 2.11BSD disk image is built from source
    211bsd-kernel.patch    the 4 changed lines of the 2.11BSD kernel (if_imp.c, if_acc.c)
    ../development/...     setup.py, start.py, build_image.py, tb.py (the test bed)
    ../log.html            what was done, and how — the development log

The disk images themselves are not in git — `make` downloads them from
https://obsolescence.dev/pidp11/:

    ncp-211bsd.gzip  ->  bsd211.dsk   1 GB (gzip ≈ 48 MB): 2.11BSD with the suite
    ncp-unix-v6.gzip ->  v6.dsk       10 MB: the Unix V6 host disk
                                      (from ncp-unix-v6; hnames: V6=40, BSD211=41)

The sha256 of the *decompressed* image is recorded in `images.txt`.  If a
downloaded image differs the setup script warns (the image on the server is
probably newer than this repo copy) and carries on — it is not an error.  If
a local `images/` file does not match its sha256 it is downloaded again: the
`images/` files are the pristine downloads — the simulators only ever write
to copies (`run/<node>/`, made fresh by every `make start`).

## Build the disk image yourself

The image is the stock PiDP-11 2.11BSD disk (2.11BSD_rq.dsk, patch 482) plus
the changes in [BUILD-DISK.md](BUILD-DISK.md).  From the stock disk the build
takes one command (~20-30 minutes, the kernel compiles on the 2.11BSD):

    python3 ../development/work/testbed/build_image.py --base 2.11BSD_rq.dsk

## The 2.11BSD disk

2.11BSD for the PDP-11 with the ARPANET IMP driver chain (if_acc/if_imp,
`/netnix` kernel) and our NCP suite in `/usr/src`:

    ncpd2.c   ncpc.c   ftp.c   sndmsg.c   teld.c   ftpd.c   Makefile
    netstart  NCP-SUITE.txt   (also /etc/rc.local → /usr/src/netstart at boot)

Accounts: `root`, password `Secret99` (on the 2.11BSD console).
`/etc/rc.local` runs `/usr/src/netstart` at boot: `ifconfig imp0 10.0.0.41`
and starts `ncpd2`, `teld`, `ftpd`.

The step-by-step walkthrough — the TAB / Ctrl-Q keys, telnet / FTP / mail examples in
both directions, and how to exit the telnet client again — is the main
README's **Test drive** section:
[../README.md#test-drive](../README.md#test-drive).  In short, from the
2.11BSD console (in `/usr/src`):

    ./ncpc 1          telnet to the V6 at 10.0.0.40 (login: root) - ^D logs out, Ctrl-C closes
    ./ftp             FTP to the V6 (Username: ftp, Password: secret)
    echo hello | ./sndmsg root      mail to a V6 user
    # on the V6: tn 41 1 → login: root → Secret99     (teld → /bin/login)
    # on the V6: ftp BSD211 → log → get / put         (ftpd)

## The test bed

The test bed puts a Unix V6 host (#40) and the 2.11BSD host (#41) behind two
simulated H316 IMPs on this machine (UDP loopback).

`make start` does the cold start for you (start.py → tui.py): the simulators
come up on ptys, the Unix V6 boots first (its login prompt is there within
seconds), then the 2.11BSD is logged in as root — its boot-time ifconfig
brings imp0 up by itself (the IMP answers the host NOOPs, "imp0: interface
reset"; no IMP restart needed) — and the Unix V6 starts its NCP daemons.
Then the two consoles are shown side by side: Unix V6 left, 2.11BSD right.
Every start runs off a fresh copy of the downloaded disk images
(`images/*.dsk` → `run/<node>/`), so the demo always begins from the same
clean state.  **TAB** switches the keyboard between them, **Ctrl-Q** stops
the test bed (`make stop` / `make status` work from another terminal too).
No tmux.

If the console shows no "imp0: interface reset" after boot (imp0 not UP),
start again: `make stop; make start`.

The simulators come from open-simh (pinned commit + the patches in `simh/`);
`setup.py` builds them into `../development/work/testbed/bin/` (`pdp11`,
`h316`).  `tb.py` looks for them in `TB_H316` / `TB_PDP11`,
`testbed/bin/`, then the known local paths.

The V6 side is the companion project
[ncp-unix-v6](https://github.com/obsolescence/ncp-unix-v6): its daemon
(smalldaemon), svrtel, srvrftp/ftpsvr and mailer serve our 2.11BSD client
programs, and our ftpd/teld serve its userftp/tn.
