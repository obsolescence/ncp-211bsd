# NCP-211BSD feasibility study (29 Dec 2026)

Question: how hard is it to bring the NCP stack from Unix V6 (where it works,
see ncp-unix-v6) to 2.11BSD on the PDP-11?

Verdict: feasible, but as a re-host of the NCP protocol, not as a port of the
V6 kernel. 2.11BSD already contains the hard half — an 1822 IMP driver chain
for exactly our ACC LH/DH interface — and exposes an AF_IMPLINK raw socket to
user land. The realistic project is: keep 2.11BSD's IMP driver, run the V6 NCP
daemon (ported to user space) on top of that raw socket, then port the
applications. Medium-hard: roughly 2–3 months part-time; the gating item is
not NCP at all — proving that 2.11BSD's if_acc/if_imp will talk to our simh
ACC device and that an IMP-enabled kernel fits in the 64K network overlay.

## What we would move (v6ncp, NOSC sources)

- ncpk kernel half: ~7,820 lines C. Driver layer (impio.c 783, acc.c 423,
  ill.c/imp11a.c/vdh*), plus V6 kernel services: ncpio.c (1280,
  /dev/ncpkernel daemon protocol), kerbuf.c (1388, 64-byte netbufs from 8
  kernel buffers ≈ 4 KB), nopcls.c+nrdwr.c (1156, the /dev/net/<HOST>
  open/read/write API), contab.c.
- ncpd daemon: ~8,855 lines (.c+.h), Largedaemon 17.6 KB binary. The actual
  NCP protocol state machine, host status, socket ops, timers — talks to the
  kernel via the ncp_open/rcv/close ↔ ncp_send/setup/mod/rdy/clean/reset
  opcode protocol.
- ncpp userland: ~11,600 lines (telnet, ftp user+server, mail, srvrtel, tn,
  getdate, hosts, band_in/out…), opening /dev/net/HOST as a char device.
- Plus the V6-C clean-ups we already know (redeclared / old declarators /
  forward decls).

## What 2.11BSD already gives us

- Full 4.3BSD TCP/IP stack in the supervisor-mode overlay netnix (/unix +
  /netnix, built together; networking needs split I/D + supervisor, i.e. an
  11/70 is fine).
- An ARPANET IMP driver chain already in the tree: sys/netimp/if_imp.c (1822
  host-host protocol: 96-bit long leaders, init NOOPs, RFNM/host table,
  host-dead…), if_imphost.c, raw_imp.c; hardware drivers sys/pdpif/if_acc.c
  (ACC LH/DH), if_css.c (DEC/CSS IMP11-A), if_sri.c. Setup doc: "the IMP
  software is ported and is in use at at least one site".
- But GENERIC ships NACC 0 / NIMP 0 / INET NO. Nobody runs this today; it is
  1990s code, ported from 4.2/4.3BSD in the 2.9BSD era, likely never
  exercised under simh. Source, not vapour, but bit-rot risk is real.
- AF_IMPLINK raw domain exists (sys/netinet/in_proto.c: impdomain + impsw,
  SOCK_RAW → rimp_output, raw_usrreq). In if_imp.c only link 155 (IP) goes
  to IP; every other link — i.e. NCP's — and all control messages go to raw
  sockets. A root process can socket(AF_IMPLINK, SOCK_RAW, …) and send/receive
  1822 messages with a user-built leader (rimp_output fills host/imp/length).
  Address mapping is the class-A form 10.host.0.imp (imp_addr_to_leader /
  imp_leader_to_addr); you must ifconfig imp0 an AF_INET address first (raw
  output looks up the interface by network), which also initialises the IMP.
- 2.11BSD is alive: patch 500 "35th Anniversary Edition" 13 Nov 2026 (Schultz,
  with Billquist and Terri Kennedy); our PiDP-11 image (systems/211bsd+,
  Chase Covello) is patch 482. 2.11BSD has AF_UNIX sockets, select, ptys.

## The memory budget (and the "remove TCP/IP" question)

2.11BSD has two 64K kernel address spaces:

- unix (user-mode kernel): overlaid — base ≤ 57344 text + OV1..OV15 8K
  slots. Adding code is ordinary overlay juggling ("too big for type 431"
  → move .o files between overlays; already needed for the PiDP11 config).
- netnix (supervisor-mode network image): **flat, NOT overlaid** (Make.nsunix
  links all NETOBJ with ld -X -i, no -Z overlays). A real 2.11BSD build
  reports text 53,888 of the 57,344-byte limit — only **3,456 bytes spare**
  (data 1,924, bss 36,732). Enabling NACC+NIMP pulls if_acc/if_imp/
  if_imphost/raw_imp text into netnix.

Can we remove TCP/IP to gain space? **Not by a config switch.** INET is the
master switch for the whole networking layer in 2.11BSD:

- conf/config: `INET YES` → `-DINET` and Make.nsunix (unix + netnix build);
  anything else → Make.sunix / Make.unix, which builds no netnix at all.
- sys/sys/uipc_domain.c is entirely inside `#ifdef INET` (domaininit,
  pffindproto, pffctlinput, timers).
So setting INET NO removes the socket layer, domains, AF_UNIX, AF_IMPLINK and
the IMP driver with it — dead end, we need precisely that layer.

What IS possible (only if the straightforward build does not fit):

- First try the honest build: INET YES, NACC 1, NIMP 1, minimal everything
  else, NS 0, NETHER 0, NSL 0 …; measure with `size netnix` (and checksys).
  NACC/NIMP may fit as-is or not.
- If over: a source-level diet in netnix — keep INET=YES (socket layer), strip
  the protocols we do not use: drop tcp_*/udp_*/ip_input/ip_output/ip_icmp/
  raw_ip/in_pcb/if_ether from Make.net, trim in_proto.c (inetsw) and the few
  INET references if_imp.c makes (ipintrq, schednetisr(NETISR_IP), ip_output),
  keep only the inet address plumbing if_imp/if_acc need (in.c: in_control,
  in_ifinit, in_iaonnetof, in_netof). Netinet is roughly 40% of the netnix
  source bytes (~180 KB of ~450 KB) — likely frees 15–20 KB of text, far more
  than NACC+NIMP needs. It is a local patch to our netnix build, with a stock
  /unix + /netnix pair kept on disk as fallback.
- Keep NCP in user space regardless: the daemon lives in a 64K-I/64K-D user
  process; V6's kernel buffering was only ~4 KB, so no kernel memory needed.

## Routes considered

Route A — port the V6 kernel half (ncpk) into 2.11BSD. Don't. ncpk is written
against V6 kernel idioms (u-area offsets, struct buf, open1 interception,
syscalls 50/51 — taken in 2.11BSD — its own inode/file plumbing). 2.11BSD is
4.3BSD-shaped (stack-passed syscall args, socket/domain layer, separate I/D,
supervisor netnix, 22-bit) and netnix already owns the IMP hardware. A
verbatim port is a rewrite of a kernel subsystem inside a full 64K image with
no overlay: months-to-a-year, high dead-end risk, purity play only.

Route B — user-space NCP daemon on 2.11BSD's existing IMP driver. Chosen.
- Build 2.11BSD (PIDP11 config) with INET YES, NACC 1, NIMP 1, NS 0; fit
  netnix; boot in simh with our patched pdp11_imp ACC device (v6ncp
  development/work tree: byte-swap, multi-datagram, INR poll) on the zoo
  H316 IMP.
- Port ncpd (8.9k lines) to 2.11BSD user C; replace its /dev/ncpkernel
  read/write with raw-socket send/recv, and build the 96-bit long leader
  (2.11BSD's struct imp_leader, format 0xF), not V6's short leader.
- Fold the non-driver half of ncpk (~4.2k lines: ncpio, kerbuf, nopcls,
  nrdwr, contab) into the daemon as connection table + buffers. Replace
  kernel sleep on inode with AF_UNIX sockets: /dev/net/HOST becomes a
  Unix-socket path the daemon serves.
- Port the V6 apps (telnet first, then a server, ftp, mail) from
  open("/dev/net/…") to connect(). 2.11BSD's native telnet/ftpd are TCP-only.
- Effort: Phase 1 IMP link bring-up (go/no-go): days–2 weeks. Phase 2
  daemon + user-space ncpkernel: 3–6 weeks. Phase 3 apps: 2–4 weeks.
  Total ~2–3 months part-time.

Route C — NCP as a new protocol family inside netnix (sockets native; BSD
telnetd/ftpd could work). Elegant end state, hardest start: no room in netnix,
hard 64K, and NCP's socket-number blocks/allocations/byte-size model does not
map onto 4.1c sockets. Months plus kernel surgery.

Route D — the cheat: 2.11BSD TCP/IP over simh DEUNA (xu) to a Pi-side relay
that bridges into the zoo's NCP. A day's work, but nothing NCP is in 2.11BSD.

## Unknowns to test first (no NCP needed)

a) netnix text fits with NACC 1/NIMP 1/INET YES (and what to cut, see above).
b) if_acc's register model vs our pdp11_imp simh device: accinit's
   accinputreset waits on IN_HRDY / IN_RMR / IN_IMPBSY; accprobe is a no-op
   for pdp11 (dtab entry acc 0167600, autoconfig vector); make sure the simh
   device's vector and CSR bits match (V6 hardcoded 270 in l.s; 2.11BSD uses
   autoconfig/dtab).
c) The long-leader layout. 2.11BSD builds the 96-bit leader; our H316 sim has
   CONVERT (long↔short) but only accepts host ≤ 3, IMP ≤ 63, and its
   long-leader field order is the 1822 wire view. After the ACC byte-swap the
   first words line up on paper (format 0x0F00, flags/mtype, htype/host);
   the link/subtype word and handling-type bits need a byte-level trace check.
d) Raw-socket semantics: protocol = link number vs wildcard, whole leader
   included in received data, RFNM host table shared, 8 in flight per host,
   root only.
e) Zoo side: host slot must be host 0–3 on its IMP; the zoo's current
   open-simh has no pdp11_imp device (our separate build/patches); a new
   cage host is the usual zoo integration job.

## People / group

Johnny Billquist is the de-facto co-steward of 2.11BSD maintenance: revived
the patch stream (448, 2012), authored 451 (securelevel sysctl), 456 (fsck
clean flag), 472 (at Y2K), 481 (telnetd gettytab), credited on PL500; hosts
the patch archive (ftp.update.uu.se / ftp.dfupdate.se); annotated the 2.11BSD
code base. Also author of the RSX-11M-PLUS TCP/IP stack (from scratch), Mim,
and regular on the PiDP-11 group. In the group's Mar 2025 "Ultrix 3.1 and
early Unix networking" thread he gave first-hand history of Network Unix:
"the earliest networking available outside of Bell Labs was the NET Unix… a
NCP implementation… only a couple of new system calls… most of the networking
work is done as a user process". The natural contact for netnix/overlay/IMP
questions.

PiDP-11 group otherwise: 2.11BSD traffic is patches/images/terminals (Chase
Covello images; patch 500 threads Nov 2026). No NCP, no IMP, nobody running
2.11BSD on ARPANET hardware.

## Prior art

No public NCP port to any V7-derived BSD exists that we could find. UoI
Network Unix is V5/V6 only (1975–81); BBN ran a V7 NCP internally ("runs on
V6 here, and on V7 at BBN" — Haverty, 1981); SRI mentions a "2.8BSD NCP-only
system" as the thing their 1982 TCP replaced; 3Com UNET on V7 had a
user-process TCP/NCP over an 1822 driver (source lost). Nothing in TUHS
beyond the V6 stack we already have. NCP-211BSD would be genuinely new work,
with our recovered NOSC source as the specification.

## Sources

- 2.11BSD source browser (patch 431): https://retro11.de/ouxr/211bsd/ —
  sys/netimp/{if_imp.c,if_imp.h,if_imphost.c,raw_imp.c},
  sys/pdpif/{if_acc.c,if_uba.c}, sys/netinet/in_proto.c, sys/net/if.h,
  sys/h/{protosw.h,socketvar.h}, sys/conf/{GENERIC,config,Make.nsunix,
  Make.net,Make.unix}, sys/sys/{uipc_domain.c,sys_net.c}.
- 2.11BSD patches: https://www.tuhs.org/Archive/Distributions/UCB/2BSD/2.11BSD/Patches/
  (PL500, 13 Nov 2026: PL500readme.txt, PL500.tap.bz2).
- 2.11BSD setup doc: Installing and Operating 2.11BSD on the PDP-11 (1995) —
  networking section, IMP options, "in use at at least one site".
- PiDP-11 group: "Updated 2.11BSD disk image for testing" (2019),
  "Ultrix 3.1 and early Unix networking" (Mar 2025), "2.11BSD patch 500"
  threads (Nov 2026); Chase Covello github.com/chasecovello/211bsd-pidp11.
- History: TCP-IP Digest vol.1 #2/#24 (1981–82), TUHS list threads on
  Network Unix (Ruizendaal/Cole/Chiappa), Haverty BBN posts.
- V6 side: our v6ncp tree (~/Documents/x5/pidp11/v6ncp) and skill
  unix-v6-ncp.
