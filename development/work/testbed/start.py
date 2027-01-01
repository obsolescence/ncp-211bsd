#!/usr/bin/env python3
"""ncp-211bsd test bed - start everything and land in the two-console view.

    python3 development/work/testbed/start.py     (or: make start)

The cold start (log §87, §91, §92):

  1. `make start` copies the downloaded disk images (images/*.dsk) to
     run/<node>/ - the simulators only write to those copies - and the
     simulators come up (imp1, imp2, imp5, v6, bsd), each on its own pty
  2. the Unix V6 boots first (rlnew, root): its shell prompt is there
     within a few seconds
  3. the 2.11BSD boots (its /etc/rc.local starts ncpd2, teld, ftpd) and is
     logged in as root; its netstart ifconfig brings imp0 up by itself:
     the IMP answers the host NOOPs ("imp0: interface reset"), no IMP
     restart needed (if the line is missing, IMP 41 is restarted as a
     fallback)
  4. the Unix V6 starts its NCP daemons (smalldaemon, ftpsvr, svrtel,
     srvrtelnet)
  5. the two consoles are shown side by side: Unix V6 (left), 2.11BSD (right)

In the view:

    TAB       switch the keyboard between the two consoles
    Ctrl-Q    stop the test bed and leave

At the 2.11BSD console:

    ./ncpc 1                  telnet to the Unix V6 (login: root)
    ./ftp                     FTP to the V6 (ls, get, put)
    echo hi | ./sndmsg root   mail to a V6 user

`make stop` / `make status` work from another terminal as well.
No tmux: the simulators run on ptys and the view is drawn by tui.py.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import tb
import tui


def die(msg):
    print()
    print(msg)
    sys.exit(1)


def main():
    for f in ('bsd211.dsk', 'v6.dsk'):
        if not os.path.exists(os.path.join(tb.IMAGES, f)):
            die('disk image %s is missing - run `make` first.' % f)
    for kind in ('h316', 'pdp11'):
        try:
            tb.simh_binary(kind)
        except SystemExit:
            die('the %s simulator is missing - run `make` first.' % kind)
    if tui.any_running():
        print('the test bed is already running - make stop first')
        sys.exit(1)
    tui.run()


if __name__ == '__main__':
    main()
