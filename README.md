# ncp-211bsd — NCP (ARPANET 1822) on 2.11BSD

> [!IMPORTANT]
> **Part of the Arpanet Reconstruction Project.**
> Run your own Arpanet: <https://obsolescence.dev/arpanet_run.html>

**The development log — the whole story, step by step — is the HTML blog:
[obsolescence.github.io/ncp-211bsd/log.html](https://obsolescence.github.io/ncp-211bsd/log.html).**

Re-hosting the Unix V6 "Network Unix" NCP stack on 2.11BSD for the PDP-11,
so a 2.11BSD machine can sit on the ARPANET next to our V6 hosts.

Companion project: [ncp-unix-v6](https://github.com/obsolescence/ncp-unix-v6)
(the working NOSC/Illinois Unix V6 NCP stack: V6 hosts on the arpanet-zoo
talking NCP to each other, to BBN-TENEX, ITS, TOPS-20AN and linux-ncp).

Route chosen: the **re-host** (route B) — keep 2.11BSD's own ARPANET IMP
driver chain (`if_acc` + `if_imp` + `if_uba`, in the `/netnix` image), run
the NCP protocol in **user space** (`ncpd2`, over `AF_IMPLINK` `SOCK_RAW`),
and write the client programs fresh for 2.11BSD (the V6 NCP source is the
protocol reference).  See [development/EXPLORATION.md](development/EXPLORATION.md).

**To run it, start at [`release/README.md`](release/README.md)**; the story is
in [`log.html`](https://obsolescence.github.io/ncp-211bsd/log.html); the
workshop (sources, tools) is under [`development/`](development/).

## Quick start — the demo test bed

    make           # the two disk images (from obsolescence.dev) + the simulators
    make start     # boot the Unix V6, the two H316 IMPs and the 2.11BSD;
                   # lands you logged in at the 2.11BSD console
    make stop      # shut it down again

Needs `python3`, `tmux` (`sudo apt install tmux`), a C compiler and `make`.
The first `make` takes a few minutes (downloads ≈50 MB of disk images + the
open-simh source, builds `pdp11-imp` and `h316`); later runs do nothing.
At the 2.11BSD prompt: `cd /usr/src`, then `./ncpc 1` → the V6 `login:`.

To rebuild the 2.11BSD disk image from the stock 2.11BSD disk:
`python3 development/work/testbed/build_image.py --base 2.11BSD_rq.dsk`
(see [release/BUILD-DISK.md](release/BUILD-DISK.md)).

## The NCP suite (status 31 Dec 2026)

Everything runs in user space over one daemon on the 2.11BSD side:

```
  ./ncpd2 &             NCP daemon: owns the IMP raw socket, /tmp/ncpsock,
                        8 concurrent sessions (outbound and inbound)
  ./ncpc 1 [host]       telnet: a byte connection to the V6's svrtel
                        (login: / shell);  ncpc lskt [host] is the generic
                        client, `ncpc -l` is the data-connection waiter
  ./ftp  [host]         FTP client (V6 srvrftp, lskt 3)           default 10.0.0.40
  ./sndmsg user [host]  network mail to a V6 user (srvrftp MAIL command)
  ./teld [lskt]         inbound telnet server on lskt 1: runs /bin/login
                        on a pty (the V6 `tn 41 1` logs in)
  ./ftpd                inbound FTP server on lskt 3 for the V6's userftp
                        and mailer: RETR/STOR (get/put) + MAIL

(ntel.c is the older direct-AF_IMPLINK telnet client from before ncpd2;
it does its own NCP handshake and does not go through the daemon.)
```

What works end to end on the test bed (2.11BSD host 41 ↔ Unix V6 host 40):

- **telnet out** — `ncpc 1` → V6 svrtel: getty `login:`, root shell, commands.
- **telnet in** — V6 `tn 41 1` → `teld` → `login:` / `Password:` → 2.11BSD
  shell (`ls`, commands); ^D closes the session.
- **ftp out** — `ftp` login (USER/PASS), `ls` (LIST), `get` (RETR),
  `put` (STOR), `delete`, `cd`, `ascii`/`binary`, `quote`, `bye`.
  Data connections: the V6 srvrftp opens them itself (its RELATIVE|DIRECT
  open arrives as a bare str); `ftp` uses an `ncpc -l`-style waiter ("L\n")
  to catch it.
- **mail out** — `sndmsg user` connects to the V6's lskt 3, sends
  `mail <user>`, writes the message to `.` and gets `256 Mail Delivered`
  (the V6 srvrftp runs /bin/sndmsg; the message lands in the V6 user's
  /.mail).
- **ftp in** — the V6's userftp (`ftp BSD211` → `log`): `get` (RETR) and
  `put` (STOR) against ftpd; **mail in** — `MAIL user` → 350 → text →
  `.` → 256 Mail Delivered, appended to /usr/spool/mail/<user>.  The V6's
  own mailer daemon (`/usr/net/etc/mailer`) delivers through the same path.

### Usage (2.11BSD console)

`/etc/rc.local` runs `/usr/src/netstart` at boot (ifconfig imp0 + ncpd2,
teld, ftpd), so the suite is up after login.  Then:

```
cd /usr/src
./ncpc 1          # telnet to the V6 at 10.0.0.40 (login: root)
./ftp             # FTP to the V6 (ls, get /etc/passwd, put file, ...)
echo hello | ./sndmsg root    # mail to V6 user root
# on the V6: tn 41 1 → login: root → password   (teld)
# on the V6: ftp BSD211 → log → get / put       (ftpd)
```

The software lives on the 2.11BSD disk in `/usr/src` (sources:
`ntel.c`, `ncpd2.c`, `ncpc.c`, `ftp.c`, `sndmsg.c`, `teld.c`, `ftpd.c`,
also kept in `development/work/bsd211-src/` here; `/etc/rc.local` copy in
`development/work/bsd211-src/rc.local`).

## Layout

- `release/` — what a visitor needs: the disk images, the how-to;
  see [`release/README.md`](release/README.md).
- `log.html` — the development log (what was done, what broke, why);
  also the publication draft: <https://obsolescence.github.io/ncp-211bsd/log.html>.
- `development/` — the workshop:
  - `work/bsd211-src/` — the 2.11BSD-side sources as they live in `/usr/src`
    (see below);
  - `work/testbed/` — the test bed: a Unix V6 host (IMP 40, #40) + IMP 40 +
    IMP 41 + a 2.11BSD host (IMP 41, #41), all on this machine over UDP,
    driven by `tb.py`; see `work/testbed/README.md`;
  - `EXPLORATION.md` — the feasibility study: what 2.11BSD already has, the
    routes considered, the risks, the memory budget, people, history.

### Test bed recipe (fresh boot)

```
python3 development/work/testbed/tb.py up imp1 imp2 v6
python3 development/work/testbed/tb.py v6boot           # V6: smalldaemon, ftpsvr, svrtel...
python3 development/work/testbed/tb.py up bsd           # rc.local runs netstart (ncpd2+teld+ftpd)
# on the 2.11BSD console: login: root
python3 development/work/testbed/tb.py down imp2 && python3 development/work/testbed/tb.py up imp2
#   wait for "imp0: interface reset" on the console (~20 s) - state UP
python3 development/work/testbed/tb.py down v6; python3 development/work/testbed/tb.py up v6; python3 development/work/testbed/tb.py v6boot
# then on the 2.11BSD: cd /usr/src; ./ncpc 1   → login:  (the V6 is fresh)
```

Notes: `ifconfig imp0 10.0.0.41` alone does not set UP — a second
`ifconfig imp0 up` does.  If `ping 10.0.0.40` says “Network is down”,
`imp_state` is not `IMPS_UP` — restart imp2 (see above).  A failed dance
leaves the V6's svrtel listener dead — `tb.py down v6; up v6; v6boot` again.
Before rebooting the 2.11BSD after a kernel build, wait for `make install`
to finish and check `/unix` `/netnix` sizes (an interrupted install once left
`/netnix` 0 bytes and broke the boot).  Check for stale simh processes
(`ss -unp | grep 32141`) — an orphan holds the IMP UDP port and the new
`imp` device stays “not attached”.

### Layout of the sources (development/work/bsd211-src/)

- `ncpd2.c` — the NCP daemon (sessions, inbound/outbound, listener,
  waiter; `/tmp/ncpsock` control protocol: `C lskt host` connect,
  `L` data waiter, `S lskt` inbound listener, `D toff moff` data-init),
- `ncpc.c` — telnet/raw connection client (`-l` waiter),
- `ftp.c` — FTP client,
- `sndmsg.c` — mail sender (V6 srvrftp MAIL),
- `teld.c` — inbound telnet server (pty + /bin/login),
- `ftpd.c` — inbound FTP server (lskt 3; RETR/STOR + MAIL),
- `Makefile`, `netstart`, `rc.local`, `NCP-SUITE.txt`,
- `ntel.c` — older direct-AF_IMPLINK telnet client,
- older experiments: `ncpd.c`, `lsend*.c`, `ldata.c`, `hh.c`, `echo.c`,
  `rfc.c`, `rfcself.c`, `selfeco.c`, `rimp.c`, `t.c`, `dump.c`, `all.c`.

### Test bed files (development/work/testbed/)

- `tb.py` — launcher: gen | up | down | status | send | v6boot | tail | log,
- `imp/` — the H316 IMP 3050 program (simh deposit files),
- `make_v6_disk.py` — builds images/v6.dsk from the v6-illinois.dsk disk,
- `tools/` — `paste_to_bsd.py`, `fsedit.py`, `dumpfs.py`, `rebuild_free.py`,
- `images/` — local only: v6.dsk, bsd211.dsk, checkpoints
  (`*.bak-checkpoint1..23`),
- `run/` — local only: per-node node.ini + console.log.

## Next

- smaller things: LIST/STAT from the V6 client (its userftp has no LIST);
- the AF_UNIX fd protocol is our own (not the V6 /dev/net); the stock V6
  network programs are not used.
