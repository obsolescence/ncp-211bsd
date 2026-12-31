# development/work/ — the workshop behind the 2.11BSD NCP suite

The working directory of the reconstruction: the 2.11BSD-side source tree
(as it lives on the disk in `/usr/src`), the test bed (a Unix V6 host, two
H316 IMPs and the 2.11BSD host on this machine over UDP), the disk-image
tools and the console scripts.  Everything `log.html` talks about lives here.

This is the bench, not the product.  To *run* the result see the top-level
`README.md` and `release/README.md`.

## I want to...

| want | use |
|---|---|
| drive the test bed (boot the V6/2.11BSD consoles, type into them) | `testbed/tb.py` |
| see the 2.11BSD sources | `bsd211-src/` |
| rebuild the suite on the 2.11BSD | on the bsd console: `cd /usr/src; make` |
| paste a changed source file onto the 2.11BSD disk | `testbed/tools/paste_to_bsd.py` |
| look inside the V6 disk image | `testbed/tools/dumpfs.py` |
| edit the V6 disk image | `testbed/tools/fsedit.py`, `rebuild_free.py` |
| make images/v6.dsk (V6 with hnames V6/BSD211) from the release disk | `testbed/make_v6_disk.py` |
| read how the test bed is wired | `testbed/README.md` |

## bsd211-src/ — the 2.11BSD-side sources (as in /usr/src)

| file | what |
|---|---|
| `ncpd2.c` | the NCP daemon: owns the IMP raw socket (`AF_IMPLINK`, `SOCK_RAW`), the `/tmp/ncpsock` AF_UNIX control protocol (`C` connect, `L` waiter, `S` listener, `D` data-init), 8 sessions |
| `ncpc.c` | telnet/raw connection client (`ncpc 1` = telnet to the V6's svrtel; `-l` = data waiter) |
| `ftp.c` | FTP client (V6 srvrftp: USER/PASS, LIST, RETR, STOR, DELE, CWD, TYPE, BYE) |
| `sndmsg.c` | mail out (V6 srvrftp MAIL command) |
| `teld.c` | inbound telnet server, lskt 1: /bin/login on a pty; re-arms itself |
| `ftpd.c` | inbound FTP server, lskt 3: RETR/STOR + MAIL into /usr/spool/mail |
| `Makefile` | `all: ncpd2 ncpc ftp sndmsg teld ftpd` |
| `netstart` | ifconfig imp0 10.0.0.41; starts ncpd2, teld, ftpd |
| `rc.local` | the /etc/rc.local copy: runs /usr/src/netstart at boot |
| `NCP-SUITE.txt` | the crib sheet kept on the 2.11BSD disk |
| `ntel.c` | older direct-AF_IMPLINK telnet client (not used with ncpd2) |
| other `.c` | earlier experiments (ncpd.c, lsend*.c, ldata.c, hh.c, rfc*.c, …) |

## testbed/ — the test bed

Three machines and two IMPs on this computer, joined by UDP:

       Unix V6 host                      2.11BSD host
     IMP 40 host 0, #40                IMP 41 host 0, #41
           |                                  |
        IMP 40   <==== modem line 1 ====>   IMP 41
       (H316 IMP 3050 program)            (H316 IMP 3050 program)

    tb.py              launcher: gen | up [NODE..] | down | status | tail NODE |
                       send NODE TEXT | v6boot | console [NODE] | log NODE
    imp/               the H316 IMP 3050 program (simh deposit files)
    make_v6_disk.py    builds images/v6.dsk from the v6-illinois.dsk release
                       disk: /usr/net/hnames = "V6 40 / BSD211 41", plus
                       /dev/net/V6 and /dev/net/BSD211
    tools/             paste_to_bsd.py, fsedit.py, dumpfs.py, rebuild_free.py
    images/            (local, not in git) v6.dsk, bsd211.dsk, checkpoints
                       *.bak-checkpoint1..23
    run/               (local, not in git) per-node node.ini + console.log

See `testbed/README.md` for the images setup, the simulators, and the wiring
(ports, addresses, host numbers).
