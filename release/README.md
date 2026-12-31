# ncp-211bsd — the release

Everything needed to run a 2.11BSD PDP-11 with the NCP (ARPANET 1822) suite
next to a Unix V6 "Network Unix" host.

    bsd211.dsk         the 2.11BSD disk with the suite in /usr/src
    v6.dsk             the Unix V6 host disk (from ncp-unix-v6, hnames:
                       V6 = 40, BSD211 = 41)
    ../development/work/testbed/    the test bed: H316 IMP 40 + IMP 41 +
                       the V6 host + the 2.11BSD host, all on this machine
    ../development/work/bsd211-src/ the sources (as on the disk)
    ../log.html        what was done, and how

The two disk images are kept locally (not in git):
`../development/work/testbed/images/bsd211.dsk` (1 GB, gzip -1 ≈ 48 MB) and
`../development/work/testbed/images/v6.dsk` (10 MB; made by
`testbed/make_v6_disk.py` from the ncp-unix-v6 release `v6-illinois.dsk`).

## The 2.11BSD disk

2.11BSD for the PDP-11 with the ARPANET IMP driver chain (if_acc/if_imp,
`/netnix` kernel) and our NCP suite in `/usr/src`:

    ncpd2.c   ncpc.c   ftp.c   sndmsg.c   teld.c   ftpd.c   Makefile
    netstart  NCP-SUITE.txt   (also /etc/rc.local → /usr/src/netstart at boot)

Accounts: `root` (the 2.11BSD root password; on the console).
`/etc/rc.local` runs `/usr/src/netstart` at boot: `ifconfig imp0 10.0.0.41`
and starts `ncpd2`, `teld`, `ftpd`.

    # after login (console)
    cd /usr/src
    ./ncpc 1          telnet to the V6 at 10.0.0.40 (login: root)
    ./ftp             FTP to the V6
    echo hello | ./sndmsg root      mail to a V6 user
    # on the V6: tn 41 1 → login: root → password     (teld → /bin/login)
    # on the V6: ftp BSD211 → log → get / put         (ftpd)

## Boot it (the test bed)

The test bed puts a Unix V6 host (#40) and the 2.11BSD host (#41) behind two
simulated H316 IMPs on this machine (UDP loopback), driven by `tb.py`:

    cd ../development/work/testbed
    python3 tb.py up imp1 imp2 v6
    python3 tb.py v6boot
    python3 tb.py up bsd
    # on the 2.11BSD console: login: root
    python3 tb.py down imp2 && python3 tb.py up imp2
    #   wait for "imp0: interface reset" (~20 s) - imp_state UP
    python3 tb.py down v6; python3 tb.py up v6; python3 tb.py v6boot
    # on the 2.11BSD: cd /usr/src; ./ncpc 1   → login:

Needs: the simh builds with the IMP devices — `pdp11-imp` (open-simh +
the patches in ncp-unix-v6's `release/simh/`) and the H316 IMP simulator
(`h316`, from the arpanet-zoo / open-simh).  `tb.py` looks for them in
`TB_H316` / `TB_PDP11`, `testbed/bin/`, then the known local paths — see
`../development/work/testbed/README.md`.

The V6 side is the companion project
[ncp-unix-v6](https://github.com/obsolescence/ncp-unix-v6): its daemon
(smalldaemon), svrtel, srvrftp/ftpsvr and mailer serve our 2.11BSD client
programs, and our ftpd/teld serve its userftp/tn.
