# ncp-211bsd — NCP (ARPANET 1822) on 2.11BSD

Re-hosting the Unix V6 "Network Unix" NCP stack on 2.11BSD for the PDP-11,
so a 2.11BSD machine can sit on the ARPANET next to our V6 hosts.

Companion project: [ncp-unix-v6](https://github.com/obsolescence/ncp-unix-v6)
(the working NOSC/Illinois Unix V6 NCP stack: V6 hosts on the arpanet-zoo
talking NCP to each other, to BBN-TENEX, ITS, TOPS-20AN and linux-ncp).

Route chosen: the **re-host** (route B) — keep 2.11BSD's own ARPANET IMP
driver chain (`if_acc` + `if_imp` + `if_uba`, in the `/netnix` image), run
the NCP protocol in **user space** (`ncpd2`, over `AF_IMPLINK` `SOCK_RAW`),
and write the client programs fresh for 2.11BSD (the V6 NCP source is the
protocol reference).  See [docs/FEASIBILITY.md](docs/FEASIBILITY.md).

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
  `.` → 256 Mail Delivered, appended to /usr/spool/mail/<user>.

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
also kept in `bsd211-src/` here; `/etc/rc.local` copy in
`bsd211-src/rc.local`).

## Layout

- `docs/FEASIBILITY.md` — the feasibility study: what 2.11BSD already has,
  the routes considered, the risks, the memory budget, people, history.
- `211bsd-log.html` — the development log (what was done, what broke, why).
- `bsd211-src/` — the 2.11BSD-side sources as they live in `/usr/src`.
- `testbed/` — the test bed: a Unix V6 host (IMP 40, #40) + IMP 40 +
  IMP 41 + a 2.11BSD host (IMP 41, #41), all on this machine over UDP,
  driven by `testbed/tb.py`; see `testbed/README.md`.

  ```
  python3 testbed/tb.py up imp1 imp2 v6
  python3 testbed/tb.py v6boot
  python3 testbed/tb.py up bsd
  ```

### Test bed recipe (fresh boot)

```
python3 testbed/tb.py up imp1 imp2 v6
python3 testbed/tb.py v6boot                    # V6: smalldaemon, ftpsvr, svrtel...
python3 testbed/tb.py up bsd                    # rc.local runs netstart (ncpd2+teld+ftpd)
# on the 2.11BSD console: login: root
python3 testbed/tb.py down imp2 && python3 testbed/tb.py up imp2
#   wait for "imp0: interface reset" on the console (~20 s) - state UP
python3 testbed/tb.py down v6; python3 testbed/tb.py up v6; python3 testbed/tb.py v6boot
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

### Layout of the sources

- `bsd211-src/` — the 2.11BSD-side sources as they live in `/usr/src`:
  - `ncpd2.c` — the NCP daemon (sessions, inbound/outbound, listener,
    waiter; `/tmp/ncpsock` control protocol: `C lskt host` connect,
    `L` data waiter, `S lskt` inbound listener),
  - `ntel.c` — telnet client,
  - `ncpc.c` — raw connection client (`-l` waiter),
  - `ftp.c` — FTP client,
  - `sndmsg.c` — mail sender (V6 srvrftp MAIL),
  - `teld.c` — inbound telnet server (pty + /bin/login),
  - older experiments: `ncpd.c`, `lsend*.c`, `ldata.c`, `hh.c`, `echo.c`,
    `rfc.c`, `rfcself.c`, `selfeco.c`, `rimp.c`, `t.c`, `dump.c`, `all.c`.
- `testbed/` — the test bed scripts and images (`tb.py`; images under
  `testbed/images/`, checkpoints `*.bak-checkpoint1..13`),
  tools (`paste_to_bsd.py`, `fsedit.py`, `dumpfs.py`).
- `211bsd-log.html` — the development log.

## Next

- smaller things: LIST/STAT from the V6 client (its userftp has no LIST);
- the AF_UNIX fd protocol is our own (not the V6 /dev/net); the stock V6
  network programs are not used.
