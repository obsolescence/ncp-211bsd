#!/usr/bin/env python3
"""ncp-211bsd — build the 2.11BSD test-bed disk image from the stock 2.11BSD disk.

    python3 development/work/testbed/build_image.py [--base FILE] [--out FILE]

Starts from the stock PiDP-11 2.11BSD disk (2.11BSD_rq.dsk, patch 482) and
does, on the 2.11BSD itself (its own cc builds everything), what turns it
into our bsd211.dsk:

  1. kernel: new config NCP211 (= PIDP11 with NACC 1, NIMP 1), -DIMP and
     NDE/NETHER 0 in the build, the two IMP driver files from
     development/work/kernel/, then make clean; make; make install; reboot
  2. the NCP suite: development/work/bsd211-src/ into /usr/src, make,
     chmod +x netstart, the /etc/rc.local hook
  3. the root password (what start.py logs in with)

The 2.11BSD console is driven through the tmux session of tb.py.  Stop the
test bed first (`make stop`): the disk image is used directly.
The build takes about 20-30 minutes (the kernel make is the long part).

Afterwards:  make start
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import tb

WORK = os.path.dirname(HERE)                       # development/work
KERNEL_DIR = os.path.join(WORK, 'kernel')
SRC_DIR = os.path.join(WORK, 'bsd211-src')
PASTE = os.path.join(HERE, 'tools', 'paste_to_bsd.py')

ROOT_PASSWORD = 'Secret99'

SUITE_FILES = ['ncpd2.c', 'ncpc.c', 'ftp.c', 'sndmsg.c', 'teld.c', 'ftpd.c',
               'Makefile', 'netstart', 'NCP-SUITE.txt']

_runid = [0]


def say(s):
    print(s, flush=True)


def die(s):
    print('\nERROR: ' + s)
    sys.exit(1)


def pane():
    return tb.tail('bsd', 300)


def lastline():
    ls = [l.strip() for l in pane().splitlines() if l.strip()]
    return ls[-1] if ls else ''


def run(cmd, timeout=120):
    """Type a command at the 2.11BSD prompt, wait for it; return its status."""
    _runid[0] += 1
    n = _runid[0]
    tag = '__E%d__' % n
    tb.send('bsd', 'echo __S%d__; ' % n + cmd + '; echo ' + tag + ' $?')
    end = time.time() + timeout
    while time.time() < end:
        for l in reversed(pane().splitlines()):
            if l.startswith(tag):
                rc = int(l[len(tag):].strip() or 0)
                # give the shell a moment to print its next prompt
                t = time.time() + 30
                while time.time() < t and not lastline().startswith('#'):
                    time.sleep(0.3)
                if rc != 0:
                    print('\n'.join(pane().splitlines()[-25:]))
                    die('command failed (status %d): %s' % (rc, cmd))
                return rc
        time.sleep(0.4)
    print('\n'.join(pane().splitlines()[-25:]))
    die('timeout after %d s: %s' % (timeout, cmd))


def paste(local, remote):
    """cat > remote at the console, paste the file, ^D (tools/paste_to_bsd.py)."""
    r = subprocess.run([sys.executable, PASTE, local, remote])
    if r.returncode != 0:
        die('paste failed: %s -> %s' % (local, remote))


def login_root():
    """At 'login:' - log in as root (the stock disk wants no password)."""
    end = time.time() + 60
    sent = False
    while time.time() < end:
        l = lastline()
        if l.startswith('#'):
            return
        if 'Password' in l and not sent:
            tb.send('bsd', '')
            sent = True
        time.sleep(0.4)
    print('\n'.join(pane().splitlines()[-15:]))
    die('could not log in as root')


def main():
    ap = argparse.ArgumentParser(
        description='Build the ncp-211bsd 2.11BSD disk image from the stock '
                    '2.11BSD disk (2.11BSD_rq.dsk, patch 482).')
    ap.add_argument('--base', default=os.path.join(tb.IMAGES, '2.11BSD_rq.dsk'),
                    help='the stock 2.11BSD disk (default: images/2.11BSD_rq.dsk)')
    ap.add_argument('--out', default=os.path.join(tb.IMAGES, 'bsd211.dsk'),
                    help='the image to write (default: images/bsd211.dsk)')
    a = ap.parse_args()

    if not os.path.exists(a.base):
        die('base disk not found: %s\n'
            '  It is the stock PiDP-11 2.11BSD disk 2.11BSD_rq.dsk (patch 482):\n'
            '  chasecovello/211bsd-pidp11, or the PiDP-11 systems\n'
            '  (obsolescence.dev/pidp11/systems.tar.gz).  Pass --base <file>.' % a.base)
    if shutil.which('tmux') is None:
        die('tmux is not installed (sudo apt install tmux)')
    for f in ('if_imp.c', 'if_acc.c'):
        if not os.path.exists(os.path.join(KERNEL_DIR, f)):
            die('missing development/work/kernel/%s' % f)
    for f in SUITE_FILES:
        if not os.path.exists(os.path.join(SRC_DIR, f)):
            die('missing development/work/bsd211-src/%s' % f)
    try:
        tb.simh_binary('pdp11')
    except SystemExit:
        die('the pdp11 simulator is missing - run `make` first')
    if tb.session_up() and (tb.window_exists('bsd') or tb.window_exists('v6')):
        die('the test bed is running - run `make stop` first')
    if os.path.exists(a.out) and os.path.exists(a.out + '.prebuild') is False:
        say('note: %s exists - keeping a copy as %s.prebuild' % (a.out, a.out))
        shutil.copyfile(a.out, a.out + '.prebuild')

    say('ncp-211bsd: building %s' % a.out)
    say('  from the stock 2.11BSD disk %s' % a.base)
    shutil.copyfile(a.base, a.out)
    say('  copied (%.0f MB)' % (os.path.getsize(a.out) / 1e6))

    tb.gen(verbose=False)
    os.makedirs(os.path.join(tb.RUN, 'bsd'), exist_ok=True)
    shutil.copyfile(a.out, os.path.join(tb.RUN, 'bsd', 'bsd211.dsk'))
    tb.up(['bsd'])
    say('booting the stock 2.11BSD ...')
    if tb.wait_for('bsd', r'login:', timeout=600) is None:
        die('the 2.11BSD did not reach the login prompt')
    tb.send('bsd', 'root')
    login_root()

    say('1/3  kernel: config NCP211 (NACC 1, NIMP 1) ...')
    run('cd /usr/src/sys/conf')
    run("sed -e 's/^NACC.*/NACC 1/' -e 's/^NIMP.*/NIMP 1/' PIDP11 > NCP211")
    run('./config NCP211')
    run('cd ../NCP211')
    run('cp ../PIDP11/Makefile Makefile')
    run("sed '1s/$/ -DIMP/' Makefile > /tmp/mk && mv /tmp/mk Makefile")
    run("sed 's/^#define NDE.*/#define NDE 0/' de.h > /tmp/dd && mv /tmp/dd de.h")
    run("sed 's/^#define NETHER.*/#define NETHER 0/' ether.h > /tmp/ee && mv /tmp/ee ether.h")
    run("sed '/accdriver/s/(caddr_t)0000000/(caddr_t)0167600/' /usr/src/sys/sys/sys_net.c > /tmp/sn && mv /tmp/sn /usr/src/sys/sys/sys_net.c")
    paste(os.path.join(KERNEL_DIR, 'if_imp.c'), '/tmp/if_imp.c')
    run('mv /tmp/if_imp.c /usr/src/sys/netimp/if_imp.c')
    paste(os.path.join(KERNEL_DIR, 'if_acc.c'), '/tmp/if_acc.c')
    run('mv /tmp/if_acc.c /usr/src/sys/pdpif/if_acc.c')

    say('     make clean; make; make install (the long part - a few minutes) ...')
    run('make clean', timeout=300)
    run('make', timeout=1800)
    run('make install', timeout=600)
    run('ls -l /unix /netnix')

    say('     rebooting with the NCP211 kernel ...')
    run('sync')
    tb.send('bsd', 'reboot')
    if tb.wait_for('bsd', r'login:', timeout=300) is None:
        die('no login prompt after the reboot')
    tb.send('bsd', 'root')
    login_root()

    say('2/3  the NCP suite: sources into /usr/src, make ...')
    run('cd /usr/src')
    for f in SUITE_FILES:
        paste(os.path.join(SRC_DIR, f), '/usr/src/' + f)
    run('make', timeout=600)
    run('chmod +x /usr/src/netstart')
    run('cp /etc/rc.local /etc/rc.local.orig')
    paste(os.path.join(SRC_DIR, 'rc.local'), '/tmp/rc.local')
    run('cp /tmp/rc.local /etc/rc.local')

    say('3/3  root password ...')
    tb.send('bsd', 'passwd')
    # the pane still shows the old '#' until passwd gets going - wait for it
    t = time.time() + 30
    while time.time() < t and 'Changing password' not in pane() \
            and 'New password' not in pane():
        time.sleep(0.3)
    end = time.time() + 90
    stage = 0
    while time.time() < end:
        l = lastline()
        if l.startswith('#'):
            break
        if 'Old password' in l and stage == 0:
            tb.send('bsd', '')
            stage = 1
        elif 'New password' in l and 'Retype' not in l and stage <= 1:
            tb.send('bsd', ROOT_PASSWORD)
            stage = 2
        elif 'Retype new password' in l and stage == 2:
            tb.send('bsd', ROOT_PASSWORD)
            stage = 3
        time.sleep(0.5)
    if stage < 2:
        print('\n'.join(pane().splitlines()[-12:]))
        die('the passwd step did not go through')

    run('sync')
    time.sleep(1)
    tb.down(['bsd'])
    # the simulator worked on run/bsd/bsd211.dsk (a copy of the image) - the
    # built disk is the run copy
    shutil.copyfile(os.path.join(tb.RUN, 'bsd', 'bsd211.dsk'), a.out)
    say('')
    say('done: %s' % a.out)
    say('  boot it with:   make start')


if __name__ == '__main__':
    main()
