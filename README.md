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

## Status (29 Dec 2026)

Test bed is up: the V6 host runs its NCP daemon on our own IMP 40 (with IMP
41 across the modem line), and the 2.11BSD disk (PiDP-11 image, patch 482)
boots multiuser under the same `pdp11_imp` simh with `set imp enabled`.

A `NACC 1 / NIMP 1` 2.11BSD kernel (`/usr/src/sys/NCP211`) builds and boots:
`attaching acc0 csr 167600`, `ifconfig imp0 10.0.0.41` and `ifconfig imp0 up`
work, `ping 127.0.0.1` is fine; `ping 10.0.0.40` still says “Network is
down”. See `211bsd-log.html` §8–§12.

## Next step

The go/no-go experiment (no NCP involved): build a 2.11BSD kernel with
`INET YES`, `NACC 1`, `NIMP 1` (pseudo-device imp) and test it under simh
with our patched `pdp11_imp` ACC device against the arpanet-zoo H316 IMP:
does `acc0` attach, does a raw-socket 1822 NOOP make it round trip, and does
`netnix` still fit in 64K of supervisor text (57344 bytes)?
