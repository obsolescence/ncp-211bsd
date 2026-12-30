# ncp-211bsd — NCP (ARPANET 1822) on 2.11BSD

Re-hosting the Unix V6 "Network Unix" NCP stack on 2.11BSD for the PDP-11,
so a 2.11BSD machine can sit on the ARPANET next to our V6 hosts.

Companion project: [ncp-unix-v6](https://github.com/obsolescence/ncp-unix-v6)
(the working NOSC/Illinois Unix V6 NCP stack: V6 hosts on the arpanet-zoo
talking NCP to each other, to BBN-TENEX, ITS, TOPS-20AN and linux-ncp).

**Status (29 Dec 2026):** started. Feasibility study done — see
[docs/FEASIBILITY.md](docs/FEASIBILITY.md). Route chosen: the **re-host**
(route B):

- keep 2.11BSD's own ARPANET IMP driver chain — `if_acc` (ACC LH/DH/11) +
  `if_imp` (1822 host-host protocol) + `if_uba`, in the supervisor-mode
  `/netnix` image;
- run the NCP protocol in **user space**: port the V6 `ncpd` daemon and fold
  the non-driver half of the V6 `ncpk` kernel (connection table, buffers,
  `/dev/net` semantics) into it;
- the link between daemon and kernel is 2.11BSD's existing
  **`AF_IMPLINK` `SOCK_RAW`** domain (the socket layer already hands all
  non-IP link messages — i.e. NCP's — and all 1822 control messages to raw
  sockets);
- the client applications stay the V6 ones (telnet, ftp, mail …), with
  `/dev/net/HOST` replaced by `AF_UNIX` sockets to the daemon.

No prior art: no public NCP port to any V7-derived BSD exists (see the
feasibility doc). The V6 NCP source is the specification.

## Layout

- `docs/FEASIBILITY.md` — the feasibility study: what 2.11BSD already has,
  the routes considered, the risks, the memory budget, people, history.
- `211bsd-log.html` — the development log (what was done, what broke, why).
- `testbed/` — the test bed: a Unix V6 host (IMP 40, #40) + IMP 40 +
  IMP 41 + a 2.11BSD host (IMP 41, #41), all on this machine over UDP,
  driven by `testbed/tb.py`; see `testbed/README.md`.

  ```
  python3 testbed/tb.py up imp1 imp2 v6
  python3 testbed/tb.py v6boot
  python3 testbed/tb.py up bsd
  ```

## Status (30 Dec 2026)

Working, end to end, on the test bed: a 2.11BSD user-space NCP client speaks
NCP to the Unix V6 host and gets an interactive telnet session.

- `ntel [host]` (2.11BSD, `/usr/src/ntel.c`, also in `bsd211-src/`) — opens an
  `AF_IMPLINK` raw socket, does the NCP handshake (RFC / STR / RTS / ALL) with
  the V6's svrtel, and gives you the V6 getty: `login: root`, shell `# `,
  commands (`echo hi`, `ls`) work.  (`-v` prints the protocol trace.)
- The 2.11BSD disk runs the `NACC 1 / NIMP 1` kernel (`/usr/src/sys/NCP211`):
  `if_acc` + `if_imp` in `/netnix`, the ACC LH/DH/11 device emulated by our
  `pdp11_imp` simh build, two H316 IMPs on UDP in between.
- Kernel fixes made on the way: `if_acc.c` `&sc->acc_if` bug; `-DIMP` in the
  netnix build; `accnordy = 0`; `if_imp.c` fake-host filter; NCP details in
  `211bsd-log.html` (§1–§46).

### Test bed recipe (fresh boot)

```
python3 testbed/tb.py up imp1 imp2 v6           # (if not already)
python3 testbed/tb.py v6boot                    # V6: smalldaemon, ftpsvr, svrtel...
python3 testbed/tb.py up bsd
# on the 2.11BSD console:
login: root
# ifconfig imp0 10.0.0.41        # queue the 3 NOOPs, imp_state=INIT
# ifconfig imp0 up
# (restart IMP 41 so the IMP runs its startup NOOPs + interface-reset)
python3 testbed/tb.py down imp2 && python3 testbed/tb.py up imp2
# then: cd /usr/src; ./ntel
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

### Layout

- `bsd211-src/` — the 2.11BSD-side sources as they live in `/usr/src`:
  `ntel.c` (the telnet client), `ncpd.c` (verbose ancestor), `lsendx.c`,
  `lsend2.c`, `lsend3.c`, `lsend.c`, `ldata.c`, `hh.c`, `echo.c`, `rfc.c`,
  `rfcself.c`, `selfeco.c`, `rimp.c`, `t.c`, `dump.c`, `all.c`.
- `testbed/` — the test bed scripts and images (`tb.py`; images under
  `testbed/images/`, backups `*.bak-checkpoint1/2`).
- `211bsd-log.html` — the development log.

## Next

- Real telnet client proper: terminal handling (raw mode, ^] escape), line
  endings; currently ntel is a line-at-a-time pipe.
- FTP (`ftpsvr` on the V6 is running) and the other V6 services.
- Multiple connections / sockets (the V6 NCP side uses socket numbers; the
  handshake here is still the single hard-coded RFC 0001/0001 link 2).
- A proper kernel-side shim or AF_UNIX daemon so the *stock* V6 network
  programs (`telnet`, `ftp`) could plug in, per docs/FEASIBILITY.md.
