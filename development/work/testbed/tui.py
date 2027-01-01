#!/usr/bin/env python3
"""ncp-211bsd test bed - the two-console view (`make start`), no tmux.

Spawns the simulators on PTYs (imp1, imp2, imp5, v6, bsd), runs the cold
start (2.11BSD root login, V6 boot sequence) and then shows two live
consoles side by side, with the instructions at the bottom:

    left    Unix V6 console
    right   2.11BSD console

    TAB      switch the keyboard between the two consoles
    Ctrl-Q   stop the test bed and leave

Plumbing:  tui.py stop | status   (used by `make stop` / `make status`)
"""
import curses
import fcntl
import os
import pty
import re
import select
import signal
import struct
import subprocess
import sys
import termios
import time
import tty

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import tb

ROOT_PASSWORD = 'Secret99'


# --- a minimal terminal screen (enough for the SIMH consoles) ----------------

class Screen:
    def __init__(self, rows, cols):
        self.rows, self.cols = rows, cols
        self.cells = [[' '] * cols for _ in range(rows)]
        self.r = self.c = 0
        self.esc = None

    def resize(self, rows, cols):
        rows = max(rows, 1)
        cols = max(cols, 1)
        cells = [[' '] * cols for _ in range(rows)]
        for r in range(min(rows, self.rows)):
            cells[r][:min(cols, self.cols)] = self.cells[r][:min(cols, self.cols)]
        self.rows, self.cols, self.cells = rows, cols, cells
        self.r = min(self.r, rows - 1)
        self.c = min(self.c, cols - 1)

    def _nl(self):
        if self.r == self.rows - 1:
            self.cells.pop(0)
            self.cells.append([' '] * self.cols)
        else:
            self.r += 1

    def feed(self, text):
        for ch in text:
            if self.esc is not None:
                if self.esc == '':
                    if ch == '[':
                        self.esc = '['
                    else:
                        self.esc = None        # ESC + single char: ignore
                elif '@' <= ch <= '~':
                    self.esc = None            # end of a CSI sequence
                continue
            if ch == '\x1b':
                self.esc = ''
            elif ch == '\r':
                self.c = 0
            elif ch == '\n':
                self._nl()
            elif ch == '\b':
                self.c = max(0, self.c - 1)
            elif ch == '\t':
                self.c = min(self.cols - 1, (self.c // 8 + 1) * 8)
            elif ' ' <= ch != '\x7f':
                if self.c >= self.cols:
                    self.c = 0
                    self._nl()
                self.cells[self.r][self.c] = ch
                self.c += 1

    def lines(self):
        return [''.join(row).rstrip() for row in self.cells]

    def text(self):
        return '\n'.join(self.lines())


# --- the bed: the simulators, one pty each -----------------------------------

class Node:
    def __init__(self, name):
        self.name = name
        self.screen = Screen(24, 60)
        self.proc = None
        self.fd = -1
        self.logf = None
        self.logpath = os.path.join(tb.RUN, name, 'console.log')


class Bed:
    def __init__(self):
        self.nodes = {name: Node(name) for name in tb.ORDER}

    def start(self, name):
        n = self.nodes[name]
        d = os.path.join(tb.RUN, name)
        os.makedirs(d, exist_ok=True)
        master, slave = pty.openpty()
        fcntl.ioctl(slave, termios.TIOCSWINSZ,
                    struct.pack('HHHH', n.screen.rows, n.screen.cols, 0, 0))
        tty.setraw(slave)
        simh = tb.simh_binary('h316' if name in tb.IMP_NAMES.values() else 'pdp11')
        n.logf = open(n.logpath, 'wb', buffering=0)
        n.proc = subprocess.Popen([simh, name + '.ini'], cwd=d,
                                  stdin=slave, stdout=slave, stderr=slave,
                                  close_fds=True)
        os.close(slave)
        n.fd = master
        with open(os.path.join(d, 'pid'), 'w') as f:
            f.write('%d\n' % n.proc.pid)

    def stop(self, name):
        n = self.nodes[name]
        if n.fd >= 0:
            try:
                os.close(n.fd)
            except OSError:
                pass
            n.fd = -1
        if n.proc is not None and n.proc.poll() is None:
            n.proc.terminate()
            try:
                n.proc.wait(0.2)       # simh catches SIGTERM: then kill
            except subprocess.TimeoutExpired:
                n.proc.kill()
                try:
                    n.proc.wait(3)
                except subprocess.TimeoutExpired:
                    pass
        n.proc = None
        if n.logf is not None:
            n.logf.close()
            n.logf = None

    def stop_all(self):
        for name in reversed(tb.ORDER):
            self.stop(name)

    def restart(self, name):
        self.stop(name)
        self.start(name)

    def pump(self, timeout=0.05):
        fds = [n.fd for n in self.nodes.values() if n.fd >= 0]
        if not fds:
            if timeout:
                time.sleep(timeout)
            return
        ready, _, _ = select.select(fds, [], [], timeout)
        for n in self.nodes.values():
            if n.fd in ready:
                try:
                    data = os.read(n.fd, 65536)
                except OSError:
                    data = b''
                if not data:
                    os.close(n.fd)
                    n.fd = -1
                    continue
                if n.logf is not None:
                    n.logf.write(data)
                n.screen.feed(data.decode('utf-8', 'replace'))

    def text(self, name):
        return self.nodes[name].screen.text()

    def send(self, name, s):
        n = self.nodes[name]
        if n.fd >= 0:
            try:
                os.write(n.fd, s.encode())
            except OSError:
                pass

    def logtext(self, name):
        try:
            with open(self.nodes[name].logpath, errors='ignore') as f:
                return f.read()
        except OSError:
            return ''


# --- the cold start (a generator: the UI loop advances it) ---------------------

class ColdStartError(Exception):
    pass


def _wait(bed, name, pattern, timeout):
    """Generator: yield until PATTERN is on the named console, or timeout."""
    rx = re.compile(pattern)
    end = time.time() + timeout
    while True:
        if rx.search(bed.text(name)):
            return True
        if time.time() >= end:
            return False
        yield


def _wait_log(bed, name, needle, n0, timeout):
    """Generator: yield until console.log has more than n0 occurrences."""
    end = time.time() + timeout
    while True:
        if bed.logtext(name).count(needle) > n0:
            return True
        if time.time() >= end:
            return False
        yield


def _pause(seconds):
    end = time.time() + seconds
    while time.time() < end:
        yield


def cold_start(bed, state):
    """The automated cold start as a generator.

    It yields while it waits; the UI loop advances it (next()), so the two
    consoles are on screen from the first second - the boot is visible.
    """
    # Unix V6 first: it boots in a couple of seconds, so its login prompt
    # is there almost at once.  The 2.11BSD boot is the slow part (~20 s
    # with a clean disk copy, ~70 s when its /usr file system is dirty).
    state['status'] = 'Unix V6: boot sequence ...'
    if not (yield from _wait(bed, 'v6', r'!', 120)):
        raise ColdStartError('the V6 never showed its boot prompt')
    bed.send('v6', 'rlnew\r')
    if not (yield from _wait(bed, 'v6', r'login:', 120)):
        raise ColdStartError('the V6 never reached the login prompt')
    bed.send('v6', 'root\r')
    if not (yield from _wait(bed, 'v6', r'(?m)^#\s*$', 60)):
        raise ColdStartError('the V6 root login did not succeed')

    state['status'] = '2.11BSD boot: waiting for its login prompt ...'
    if not (yield from _wait(bed, 'bsd', r'login:', 300)):
        raise ColdStartError('the 2.11BSD never reached the login prompt')
    bed.send('bsd', 'root\r')
    state['status'] = '2.11BSD: logging in as root ...'
    if not (yield from _wait(bed, 'bsd', r'Password:', 60)):
        raise ColdStartError('no Password: prompt on the 2.11BSD console')
    bed.send('bsd', ROOT_PASSWORD + '\r')
    if not (yield from _wait(bed, 'bsd', r'(?m)^#\s*$', 120)):
        raise ColdStartError('the 2.11BSD root login did not succeed')
    bed.send('bsd', 'cd /usr/src\r')
    yield from _pause(0.5)

    # imp0 comes up by itself at boot: netstart's ifconfig sends the
    # host NOOPs and the H316 answers with its 3 NOOPs + type 10
    # ("imp0: interface reset").  With a clean disk the 2.11BSD boots in
    # ~20 s and the line arrives a few seconds after the login - wait for
    # it; only when it stays missing, restart IMP 41 (the old fallback).
    if not (yield from _wait_log(bed, 'bsd', 'imp0: interface reset', 0, 30)):
        state['status'] = 'no "imp0: interface reset" - restarting IMP 41 (fallback) ...'
        n0 = bed.logtext('bsd').count('imp0: interface reset')
        bed.restart('imp2')
        if not (yield from _wait_log(bed, 'bsd', 'imp0: interface reset', n0, 180)):
            state['status'] = 'WARNING: no "imp0: interface reset" seen - the IMP may be down; continuing'

    state['status'] = 'Unix V6: starting its NCP daemons ...'
    bed.send('v6', '/usr/net/etc/smalldaemon &\r')
    n0 = bed.logtext('v6').count('Daemon process number')
    yield from _wait_log(bed, 'v6', 'Daemon process number', n0, 120)
    bed.send('v6', '/usr/net/etc/ftpsvr &\r')
    bed.send('v6', '/usr/net/etc/svrtel &\r')
    bed.send('v6', '/usr/net/etc/srvrtelnet &\r')
    # The V6 kernel prints #ncw lines around the daemon messages, and the
    # daemons' own "New Telnet server: Awaiting connection" lines get
    # interleaved/garbled on the busy console ("New Telnet servear: ...") -
    # do not match that text.  Each daemon opens /dev/net and the kernel's
    # '#ncw op=1' (kw setup) lines, atomic printfs, count them: wait for
    # three more of those.
    n0 = bed.logtext('v6').count('#ncw op=1')
    end = time.time() + 30
    while bed.logtext('v6').count('#ncw op=1') < n0 + 3:
        if time.time() >= end:
            state['status'] = 'WARNING: the V6 daemons did not all report - continuing'
            break
        yield
    state['status'] = 'ready - the test bed is up'


def ensure_images():
    """`make start` always boots the clean, posted disk images.

    The images/ files must be the downloads listed in release/images.txt
    (their sha256).  If one is missing or differs - an older working disk
    left in images/ - the posted image is downloaded first (setup.get_images).
    """
    import setup
    for row in setup.read_manifest():
        p = os.path.join(tb.IMAGES, row['file'])
        if os.path.exists(p) and setup.sha256_file(p) == row['sha']:
            continue
        print('%s: %s - downloading the posted image again'
              % (row['file'], 'missing' if not os.path.exists(p) else 'not the posted one'))
        if not setup.get_images():
            raise SystemExit('could not download the clean disk images '
                             '(is obsolescence.dev reachable?)')
        break


def run():
    """Start the simulators and show the two consoles at once: the cold
    start runs inside the UI loop (generator cold_start), so the boot of
    both machines is visible while it happens."""
    ensure_images()                    # the clean, posted disks (or fetch them)
    tb.gen(verbose=False)
    for name in tb.ORDER:              # fresh copies of the downloaded images
        tb.fresh_image(name)
    bed = Bed()
    try:
        for name in tb.ORDER:
            bed.start(name)
            time.sleep(0.4)
        try:
            ui(bed)
        except ColdStartError as e:
            print()
            print('ERROR: %s' % e)
            sys.exit(1)
    finally:
        bed.stop_all()
    print('stopped')


# --- the two-pane view --------------------------------------------------------

HINTS = [
    ' TAB = switch the keyboard between the consoles  |  Ctrl-Q = stop the test bed',
    ' 2.11BSD -> V6:   ./ncpc 1                  (login: root)',
    ' V6 -> 2.11BSD:   tn 41 1                   (login: root, Password: Secret99)',
    ' exit telnet:  ./ncpc 1:  log out with ^D, then Ctrl-C closes the connection',
    '               tn 41 1:   ^D logs out, Ctrl-\\ quits tn',
]


def _draw(scr, bed, focus, status=''):
    h, w = scr.getmaxyx()
    scr.erase()
    nh = h - len(HINTS) - 2                    # the console panes: rows 0..nh-1
    if nh < 3 or w < 24:
        scr.addstr(0, 0, 'terminal too small - enlarge the window')
        scr.refresh()
        return
    mid = w // 2                               # the divider column
    lw = mid                                   # left pane:  cols 0..mid-1
    rx0 = mid + 1                              # right pane: cols mid+1..w-1
    rw = w - rx0
    for i, name in enumerate(('v6', 'bsd')):
        x0, pw = (0, lw) if i == 0 else (rx0, rw)
        title = ' Unix V6 ' if name == 'v6' else ' 2.11BSD '
        if name == focus:
            title += '(keyboard) '
        scr.addnstr(0, x0, title, pw - 1, curses.A_REVERSE)
        n = bed.nodes[name]
        n.screen.resize(nh - 1, max(1, pw - 1))
        for r, line in enumerate(n.screen.lines()[:nh - 1]):
            if line:
                scr.addnstr(1 + r, x0, line, pw - 1)
    for y in range(nh):                        # the vertical divider
        scr.addnstr(y, mid, '|', 1)
    scr.addnstr(nh, 0, '-' * mid + '+' + '-' * (w - mid - 1), w - 1)
    scr.addnstr(nh + 1, 0, (' ' + status)[:w - 1], w - 1, curses.A_BOLD)
    for i, text in enumerate(HINTS):
        scr.addnstr(nh + 2 + i, 0, text[:w - 1], w - 1)
    scr.refresh()


def ui(bed):
    scr = curses.initscr()
    state = {'status': 'starting the simulators (imp1 imp2 imp5 v6 bsd) ...'}
    gen = None
    try:
        curses.noecho()
        curses.raw()
        scr.keypad(True)
        scr.timeout(100)
        focus = 'bsd'
        gen = cold_start(bed, state)
        while True:
            bed.pump(0.02)
            if all(n.fd < 0 for n in bed.nodes.values()):
                break                      # every simulator is gone (make stop)
            _draw(scr, bed, focus, state['status'])
            if gen is not None:
                try:
                    next(gen)
                except StopIteration:
                    gen = None
            ch = scr.getch()
            if ch == -1:
                continue
            if ch == 17:                       # Ctrl-Q: leave
                break
            if ch == 9:                        # TAB: other console
                focus = 'v6' if focus == 'bsd' else 'bsd'
            elif ch == curses.KEY_RESIZE:
                pass
            elif ch == curses.KEY_BACKSPACE:
                bed.send(focus, '\b')
            elif ch < 256:
                bed.send(focus, '\r' if ch in (10, 13) else chr(ch))
    finally:
        curses.endwin()


# --- stop / status (the pid files in run/<node>/pid) --------------------------

def _pid(name):
    p = os.path.join(tb.RUN, name, 'pid')
    try:
        with open(p) as f:
            return int(f.read().strip())
    except (OSError, ValueError):
        return None


def _alive(pid):
    try:
        os.kill(pid, 0)
    except OSError:
        return False
    try:                                  # a zombie is not alive
        with open('/proc/%d/stat' % pid) as f:
            if f.read().rsplit(')', 1)[1].split()[0] == 'Z':
                return False
    except (OSError, IndexError):
        pass
    return True


def any_running():
    return any(_pid(n) and _alive(_pid(n)) for n in tb.ORDER)


def stop():
    for name in reversed(tb.ORDER):
        pid = _pid(name)
        if pid and _alive(pid):
            try:
                os.kill(pid, signal.SIGTERM)
            except OSError:
                pass
            # simh catches SIGTERM (it drops to its sim> prompt and stays) -
            # give it a moment, then kill it
            for _ in range(10):
                time.sleep(0.1)
                if not _alive(pid):
                    break
            else:
                try:
                    os.kill(pid, signal.SIGKILL)
                except OSError:
                    pass
                time.sleep(0.2)
            print('%s: stopped' % name)
        else:
            print('%s: not running' % name)


def status():
    for name in tb.ORDER:
        pid = _pid(name)
        if pid and _alive(pid):
            print('%-5s up   pid %d' % (name, pid))
        else:
            print('%-5s -- stopped' % name)


def main():
    if len(sys.argv) > 1 and sys.argv[1] == 'stop':
        stop()
    elif len(sys.argv) > 1 and sys.argv[1] == 'status':
        status()
    else:
        print('usage: tui.py stop | status')
        sys.exit(2)


if __name__ == '__main__':
    main()
