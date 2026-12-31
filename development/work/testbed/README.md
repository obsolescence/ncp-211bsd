# NCP-211BSD test bed

Three machines and two IMPs on this computer, joined by UDP:

       Unix V6 host                      2.11BSD host
     IMP 40 host 0, #40                IMP 41 host 0, #41
           |                                  |
        IMP 40   <==== modem line 1 ====>   IMP 41
       (H316 IMP 3050 program)            (H316 IMP 3050 program)

  host number = host slot * 64 + IMP number  ->  40 and 41
  (the 1822 leader's "host" byte; the 96-bit/long-leader form splits it
   into host index (2 bits) + IMP (6 bits))

UDP ports (localhost):

   32040  IMP 40 hi1  (host link end)    32140  v6  imp device (host end)
   32041  IMP 41 hi1                     32141  bsd imp device
   32240  IMP 40 mi1                     32241  IMP 41 mi1  (modem line)

## Files

    tb.py              launcher: gen | up [NODE..] | down | status | tail NODE |
                       send NODE TEXT | v6boot | console [NODE] | log NODE
    imp/               impconfig.simh + impcode.simh: the original H316 IMP
                       3050 program (Sep 1973) as a simh deposit file, from
                       the ARPANET reconstruction (tenex-zoo net/, same files
                       the arpanet-zoo uses; attribution in README.tenex-zoo.md)
    tools/             dumpfs.py fsedit.py rebuild_free.py — V6 file system
                       reader/writer (from ncp-unix-v6 development/work)
    make_v6_disk.py    builds images/v6.dsk from the v6-illinois.dsk release
                       disk: /usr/net/hnames = "V6 40 / BSD211 41",
                       /dev/net/V6 (char 0200, 40), /dev/net/BSD211 (char 0200, 41)
    images/            not in git: v6-illinois.dsk (unzip ncp-unix-v6
                       release/v6-disks.zip), v6.dsk (made by make_v6_disk.py),
                       bsd211.dsk (copy of the PiDP-11 2.11BSD disk,
                       /opt/pidp11/systems/211bsd+/2.11BSD_rq.dsk)
    run/               not in git: per-node node.ini + console.log

## Setting up the images

    cd development/work/testbed/images
    unzip -q ~/Documents/x5/pidp11/v6ncp/release/v6-disks.zip
    cd ../../.. && python3 development/work/testbed/make_v6_disk.py
    cp -n /opt/pidp11/systems/211bsd+/2.11BSD_rq.dsk development/work/testbed/images/bsd211.dsk

## Simulators

`tb.py` looks for the two simh builds in this order: TB_H316 / TB_PDP11
environment variables, `testbed/bin/<name>`, then the known local paths:

  h316      ~/Documents/x5/arpanet2/arpanet-zoo/run/ext/open-simh/BIN/h316
  pdp11     ~/Documents/x5/pidp11/v6ncp/development/work/simh/pdp11-imp

  (the pdp11 build has the ACC LH-DH/11 "imp" device; the zoo's pdp11 is
   the same binary).

## Running

    python3 development/work/testbed/tb.py up imp1 imp2 v6
    python3 development/work/testbed/tb.py v6boot            # types rlnew, login root, starts the daemons
    python3 development/work/testbed/tb.py up bsd            # 2.11BSD boots multiuser (login root, password Secret99)
    python3 development/work/testbed/tb.py status
    python3 development/work/testbed/tb.py tail v6 -n 30
    python3 development/work/testbed/tb.py send v6 "ls /usr/net"
    python3 development/work/testbed/tb.py console v6        # attach tmux (session 'tb')
    python3 development/work/testbed/tb.py down              # stop all (^E, q — simh's WRU is ^E)
    python3 development/work/testbed/tb.py log v6            # the console.log file

Each node is a tmux window in session `tb` (socket development/work/testbed/run/tb.sock),
so the simulators keep running between commands; `tail`/`send` read and
type into the window. Set TB_IMP_DEBUG=1 when starting an IMP to have
simh log the hi1/mi1 message traffic (`set debug stderr`, `set hi1 debug=...`).

## What is configured, and why

* HOST34 (H316 location 001005) = 177774: 3 modem lines / 4 host
  interfaces, the same split the arpanet-zoo uses (host 0 = hi1,
  line 1 = mi1).
* dep 3623 000000 and dep 6512 101000 are the arpanet-zoo / tenex-zoo
  patches to the IMP 3050 program (see tenex-zoo net/imp.sh for the
  commentary).
* IMP 41's hi1 has `set hi1 convert`: 2.11BSD (if_imp) speaks the 96-bit
  ("long") leader, the H316 converts to/from the IMP's 32-bit short
  leader. The V6 host speaks the short leader form itself (the V6
  netleader *is* the LH-DH long leader in memory), so IMP 40's hi1 has no
  convert.

## Gotchas learned the hard way

* simh's WRU/interrupt character is ^E (0x05) for both the H316 and the
  PDP-11 builds here. `tb.py down` sends ^E then `q`.
* Do NOT pipe simh's stdout (`... | tee console.log`): sim_console then
  sees a pipe, not a tty, and ^E never stops the machine. `tb.py` lets
  simh own the tmux pane's tty and copies the console with tmux
  `pipe-pane` instead.
* tmux capture-pane strips trailing blanks: match prompts without them
  (`login:`, `#`), not `login: ` / `# `.
* The IMP 3050 program sends its periodic background report (34 and 55
  words) to the host interface it is told to report to; the V6 driver
  answers `IMP:HH Ldr format` for each one (see log.html §5).
  Open item.
