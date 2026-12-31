# kernel/ — the two patched 2.11BSD IMP driver files

These are the 2.11BSD kernel source files that differ from stock (the whole
diff is [`release/211bsd-kernel.patch`](../../../release/211bsd-kernel.patch)):

    if_imp.c    ->  /usr/src/sys/netimp/if_imp.c
    if_acc.c    ->  /usr/src/sys/pdpif/if_acc.c

(A third change is one line in /usr/src/sys/sys/sys_net.c — the ACC CSR
address 0000000 → 0167600 — done by build_image.py with sed, not a file
here.)

`build_image.py` pastes them over the stock 2.11BSD files and rebuilds the
kernel (config NCP211).  They are the stock (patch 482) sources plus:

- if_imp.c: the fake-host filter in impinput (il_host >= 252 dropped);
  impnoops() sends a 12-byte imp_leader with dl_link = 0
- if_acc.c: accrint() passes sc->acc_if (not &sc->acc_if) to if_rubaget() —
  2.11BSD's own bug: every received message got the wrong source address

if_acc.c here is the *clean* version — the working disk also carries a
no-op leftover (`int accnordy = 0;`) from an experiment; it is omitted.
