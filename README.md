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

## Test drive

`make start` boots the four simulators in a tmux session and lands you at
the 2.11BSD console (window `bsd`, in `/usr/src`).  One tmux window per
simulator:

| window | what it is |
|--------|------------|
| `imp1` | H316 IMP 40 — the Unix V6's IMP |
| `imp2` | H316 IMP 41 — the 2.11BSD's IMP |
| `v6`   | Unix V6 console — root shell (no password) |
| `bsd`  | 2.11BSD console — root shell (password `Secret99`) |

### tmux keys

| key | action |
|-----|--------|
| `Ctrl-b` then `n` | next window: imp1 → imp2 → v6 → bsd → imp1 … |
| `Ctrl-b` then `p` | previous window |
| `Ctrl-b` then `0` `1` `2` `3` | straight to imp1 / imp2 / v6 / bsd |
| `Ctrl-b` then `d` | detach — the test bed keeps running |

Re-attach from the repo directory:

    tmux -S development/work/testbed/run/tb.sock attach -t tb

or pick a window and attach in one go:

    python3 development/work/testbed/tb.py console v6

`make stop` shuts the whole test bed down.

### On the 2.11BSD console (`bsd` window, in /usr/src)

| task | command | what happens |
|------|---------|--------------|
| telnet to the V6 | `./ncpc 1` | `login:` → `root` (no password) → V6 shell (`ls`, `date`, …). **^D logs out** (V6 shell exits → `login:` again, same connection — you can log in again without reconnecting). **Ctrl-C closes** the connection and gives the 2.11BSD prompt back — log out with ^D first (the V6 has only one pty: ttyA) |
| FTP to the V6 | `./ftp` | `Username: ftp` → `Password: secret` → `ftp> ls`, `ftp> get /etc/passwd /tmp/pwv6` (get remote local), `ftp> put /tmp/up1 up1` (put local remote), `ftp> bye` |
| mail to a V6 user | `echo hello | ./sndmsg root` | ends with `256 Mail Delivered`; read it on the V6: `cat /.mail` (the V6 login says "You have mail.") |
| read the 2.11BSD mailbox | `cat /usr/spool/mail/root` | mail addressed to 2.11BSD `root` |

### On the Unix V6 console (`v6` window)

| task | command | what happens |
|------|---------|--------------|
| telnet to the 2.11BSD | `tn 41 1` | `login:` → `root` → `Password:` → `Secret99` → 2.11BSD shell. Exit: **Ctrl-D** (logs out) or **Ctrl-\\** (quits `tn`) |
| FTP to the 2.11BSD | `ftp BSD211` | `log` (any name/password) → `get auto1 hello` (remote local), `!cat hello`, `put hello upfile`, `bye` |
| mail to the 2.11BSD | see below | |

Mail from the V6 to the 2.11BSD goes through the V6's mailer: the queue file's
first line is `host:userlist:return:` (`BSD211:root::`), the rest is the message —

    echo BSD211:root:: > /usr/netmail/m1
    echo hello from the V6 >> /usr/netmail/m1
    /usr/net/etc/mailer 20 3 1 &
    # after ~20 s, on the 2.11BSD:  cat /usr/spool/mail/root

(With all the V6 daemons running the 16-bit V6 can say `No mem` when you
start the mailer — it is tight on memory.)

Note: the V6's "Old Telnet server" takes connection after connection, but it
has a single pty only (`ptyA`/`ttyA` — `ls /dev` on the V6).  A `./ncpc 1`
that follows a session closed with Ctrl-C *without logging out first* is
accepted and answers `Sorry, no ptys` (the V6's login on ttyA is still
there).  So **log out with ^D before Ctrl-C**: ncpc sends the V6's
end-of-file character down the connection (it is `CEOT = 032`, ^Z, in this
V6 — not ^D), the shell exits and `login:` comes back on the same
connection.  If a `./ncpc 1` stops answering altogether, or the V6 is out of
memory (`No mem` on its `ps`), reboot it:

    python3 development/work/testbed/tb.py down v6; python3 development/work/testbed/tb.py up v6; python3 development/work/testbed/tb.py v6boot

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

### On the 2.11BSD disk

`/etc/rc.local` runs `/usr/src/netstart` at boot (ifconfig imp0 + ncpd2,
teld, ftpd), so the suite is up after login — see [Test drive](#test-drive)
above for the commands.  The software lives on the 2.11BSD disk in `/usr/src`
(sources: `ntel.c`, `ncpd2.c`, `ncpc.c`, `ftp.c`, `sndmsg.c`, `teld.c`,
`ftpd.c`; also kept in `development/work/bsd211-src/` here; `/etc/rc.local`
copy in `development/work/bsd211-src/rc.local`).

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
python3 development/work/testbed/tb.py up imp1 imp2 v6 bsd   # rc.local runs netstart (ncpd2+teld+ftpd)
# on the 2.11BSD console: login: root  →  cd /usr/src
#   imp0 is already up: the boot-time ifconfig made the IMP answer its NOOPs
#   ("imp0: interface reset" on the console) - no IMP restart needed
python3 development/work/testbed/tb.py v6boot                # V6: smalldaemon, ftpsvr, svrtel...
# then on the 2.11BSD: ./ncpc 1   → login:
```

This is what `make start` does (the V6 boots last, once the 2.11BSD is on
the net — the other order works too, the V6 then picks host 41 up from the
2.11BSD's first message).

Notes: `ifconfig imp0 10.0.0.41` alone does not set UP — a second
`ifconfig imp0 up` does.  At boot the IMP sends its 3 NOOPs + interface
reset as soon as it sees the host (console: `imp0: interface reset`), so
the state goes `IMPS_UP` by itself.  If that line is missing, or
`ping 10.0.0.40` says “Network is down” (`imp_state` is not `IMPS_UP`) —
restart imp2: `tb.py down imp2; tb.py up imp2` (~20 s).  If `./ncpc 1`
stops answering (or the V6 says `No mem`), reboot the V6:
`tb.py down v6; up v6; v6boot`.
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
