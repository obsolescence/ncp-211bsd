#!/usr/bin/env python3
"""ncp-211bsd test bed - start everything and land at the 2.11BSD console.

    python3 development/work/testbed/start.py     (or: make start)

The cold start (log §77/§79):

  1. the two H316 IMPs and the Unix V6 come up; the V6 boots and starts its
     NCP daemons (smalldaemon, ftpsvr, svrtel, srvrtelnet)
  2. the 2.11BSD boots (its /etc/rc.local starts ncpd2, teld, ftpd) and is
     logged in as root
  3. IMP 41 is restarted once; its startup NOOPs bring the 2.11BSD's imp0
     up ("imp0: interface reset")
  4. the Unix V6 is booted again (it has to see the 2.11BSD alive on the net)
  5. the tmux session is attached at the 2.11BSD console

At the 2.11BSD prompt:

    ./ncpc 1                  telnet to the Unix V6 (login: root)
    ./ftp                     FTP to the V6 (ls, get, put)
    echo hi | ./sndmsg root   mail to a V6 user

Ctrl-b n = next window (imp1, imp2, v6, bsd); Ctrl-b d = detach;
`make stop` halts the test bed.
"""
import os
import shutil
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import tb   # the test bed launcher (same directory)

# the 2.11BSD root password of the test-bed disk image (documented in log.html)
ROOT_PASSWORD = 'Secret99'


def die(msg):
    print()
    print(msg)
    sys.exit(1)


def wait_v6_ready(timeout=180):
    """Wait until the V6's svrtel is listening (its 'Awaiting connection')."""
    end = time.time() + timeout
    while time.time() < end:
        if 'Awaiting connection' in tb.tail('v6', 200):
            return True
        time.sleep(0.5)
    return False


def attach():
    """Attach the tmux session at the 2.11BSD console (or say how to)."""
    tb.tmux('select-window', '-t', '%s:bsd' % tb.SESSION)
    if sys.stdin.isatty() and sys.stdout.isatty():
        os.execvp('tmux', ['tmux', '-S', tb.SOCK, 'attach', '-t', tb.SESSION])
    print()
    print('attach with:  python3 development/work/testbed/tb.py console bsd')
    print('       or:    tmux -S %s attach -t %s' % (tb.SOCK, tb.SESSION))


def main():
    if shutil.which('tmux') is None:
        die('tmux is not installed - the test bed needs it:\n'
            '    sudo apt install tmux   (or your package manager)')
    for f in ('bsd211.dsk', 'v6.dsk'):
        if not os.path.exists(os.path.join(tb.IMAGES, f)):
            die('disk image %s is missing - run `make` first.' % f)
    for kind in ('h316', 'pdp11'):
        try:
            tb.simh_binary(kind)
        except SystemExit:
            die('the %s simulator is missing - run `make` first.' % kind)

    if tb.session_up() and tb.window_exists('bsd'):
        print('the test bed is already running - attaching')
        attach()
        return

    def say(s):
        print(s, flush=True)

    say('ncp-211bsd test bed - cold start')
    say('1/6  IMPs + Unix V6: starting ...')
    tb.gen(verbose=False)
    tb.up(['imp1', 'imp2', 'v6'])
    tb.v6_boot()
    # a leftover simulator (an old test bed, an interrupted run) still holding
    # the UDP ports: the sims then start with "Can't open Datagram socket"
    # and the IMP links are dead
    for name in ('imp1', 'imp2'):
        if 'Datagram socket' in tb.tail(name, 100):
            die('the %s simulator could not open its UDP port (still in use).\n'
                '   Is another test bed running?  make stop, then make start.' % name)

    say('2/6  2.11BSD: booting (takes a minute or two) ...')
    tb.up(['bsd'])
    if tb.wait_for('bsd', r'login:', timeout=300) is None:
        die('the 2.11BSD never reached the login prompt - see `tb.py tail bsd`.')
    tb.send('bsd', 'root')
    if tb.wait_for('bsd', r'Password:', timeout=60) is None:
        die('no Password: prompt - see `tb.py tail bsd`.')
    tb.send('bsd', ROOT_PASSWORD)
    if tb.wait_for('bsd', r'(?m)^#\s*$', timeout=120) is None:
        die('the 2.11BSD root login did not succeed - see `tb.py tail bsd`.')
    say('     logged in as root')

    say('3/6  restarting IMP 41: its startup NOOPs bring imp0 up ...')
    # (the console already shows one "imp0: interface reset" from the boot-time
    #  ifconfig - wait for a NEW one, i.e. a higher occurrence count)
    seen = tb.tail('bsd', 2000).count('imp0: interface reset')
    tb.down(['imp2'])
    tb.up(['imp2'])
    end = time.time() + 180
    got = False
    while time.time() < end:
        if tb.tail('bsd', 2000).count('imp0: interface reset') > seen:
            got = True
            break
        time.sleep(0.5)
    if not got:
        say('     WARNING: no new "imp0: interface reset" seen - the IMP may be down; continuing.')

    say('4/6  rebooting the Unix V6 (it must see the 2.11BSD alive) ...')
    tb.down(['v6'])
    tb.up(['v6'])
    tb.v6_boot()
    if not wait_v6_ready():
        say('     WARNING: the V6 svrtel did not report "Awaiting connection" - continuing')

    tb.send('bsd', 'cd /usr/src')
    time.sleep(0.5)

    say('5/6  checking that the V6 answers (./ncpc 1) ...')
    ok = False
    for attempt in (1, 2):
        # count: the console scrollback already has "login:" from our own
        # console login - wait for a NEW one (the V6 svrtel prompt)
        seen = tb.tail('bsd', 2000).count('login:')
        tb.send('bsd', './ncpc 1')
        end = time.time() + 30
        while time.time() < end:
            if tb.tail('bsd', 2000).count('login:') > seen:
                ok = True
                break
            time.sleep(0.5)
        if ok:
            break
        say('     no login: - closing the connection and trying again ...')
        tb.tmux('send-keys', '-t', '%s:bsd' % tb.SESSION, 'C-c')
        time.sleep(1.0)
    if ok:
        say('     the V6 answered login: - closing the test connection')
        tb.tmux('send-keys', '-t', '%s:bsd' % tb.SESSION, 'C-c')
        time.sleep(1.0)
    else:
        say('     WARNING: ./ncpc 1 got no answer - see the bsd window')

    # the V6's "Old Telnet server" takes one connection per boot (a second one
    # hangs until the 60 s timeout) - reboot the V6 once more so the user's
    # own ./ncpc 1 is the first connection
    say('6/6  one more V6 reboot (the V6 svrtel serves one connection per boot) ...')
    tb.down(['v6'])
    tb.up(['v6'])
    tb.v6_boot()
    wait_v6_ready()

    # the hints must be where the user looks: on the 2.11BSD console (the
    # stdout text below is covered by the tmux screen as soon as we attach)
    for h in ("echo 'the test bed is up.   At this prompt:'",
              "echo '  ./ncpc 1                  telnet to the Unix V6  (login: root)'",
              "echo '  ./ftp                     FTP to the V6'",
              "echo '  echo hi | ./sndmsg root   mail to a V6 user'",
              "echo 'Ctrl-b n = next window,  Ctrl-b d = detach,  make stop'"):
        tb.send('bsd', h)
        time.sleep(0.4)

    say('')
    say('the test bed is up - the 2.11BSD console, in /usr/src:')
    say('')
    say('    ./ncpc 1                  telnet to the Unix V6  (login: root)')
    say('    ./ftp                     FTP to the V6')
    say('    echo hi | ./sndmsg root   mail to a V6 user')
    say('')
    say('Ctrl-b n = next window (imp1, imp2, v6, bsd);  Ctrl-b d = detach;  make stop')
    attach()


if __name__ == '__main__':
    main()
