#!/usr/bin/env python3
"""NCP-211BSD test bed launcher.

Topology (everything on this machine, over UDP):

        Unix V6 host                     2.11BSD host
      IMP 40 host 0, #40               IMP 41 host 0, #41
            |                                 |
         IMP 40  <--- modem line 1 --->   IMP 41
                                              |
                                        modem line 2
                                              |
                                           IMP 5     (the NCC's IMP, no host)

  imp1  H316 IMP 40 (Open SIMH h316)     host link hi1 -> v6, mi1 -> imp2
  imp2  H316 IMP 41 (Open SIMH h316)     host link hi1 -> bsd (long-leader
                                          conversion on), mi1 -> imp1, mi2 -> imp5
  imp5  H316 IMP 5 (the NCC's IMP)       mi1 -> imp2 (the 3050 reports go here
                                          instead of falling back to IMP 40/41)
  v6    Unix V6 + NOSC/Illinois NCP      pdp11-imp, RL02 disk images/v6.dsk
  bsd   2.11BSD                          pdp11-imp, RA disk images/bsd211.dsk

Each node runs in a tmux window (session 'tb', socket testbed/run/tb.sock);
`tb.py tail NODE` reads the window, `tb.py send NODE TEXT` types into it.
(`make start` uses tui.py instead - the simulators on ptys, two panes.)

Usage: tb.py gen | up [NODE...] | down [NODE...] | status | tail NODE [-n N]
       tb.py send NODE TEXT | console [NODE] | log NODE [N]
"""
import argparse
import os
import re
import shlex
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
IMAGES = os.path.join(HERE, 'images')
RUN = os.path.join(HERE, 'run')
IMP_DIR = os.path.join(HERE, 'imp')
SOCK = os.path.join(RUN, 'tb.sock')
SESSION = 'tb'

# --- the test network description -------------------------------------------

V6_IMP, V6_HOST = 40, 0          # z6 host: address = host*64 + imp = 40
BSD_IMP, BSD_HOST = 41, 0        # 2.11BSD host: address 41; AF_INET form 12.0.0.41?
NCC_IMP = 5                      # the NCC's IMP (BBNIMP): the 3050's statistics reports go there
# IMP number and host slot per host node
HOSTS = {
    'v6':  dict(imp=V6_IMP,  host=V6_HOST),
    'bsd': dict(imp=BSD_IMP, host=BSD_HOST),
}
IMP_NAMES = {V6_IMP: 'imp1', BSD_IMP: 'imp2', NCC_IMP: 'imp5'}

# modem links: (imp, line) <-> (imp, line)
LINKS = [((V6_IMP, 1), (BSD_IMP, 1)),      # the V6's IMP <-> the 2.11BSD's IMP
         ((BSD_IMP, 2), (NCC_IMP, 1))]     # the 2.11BSD's IMP <-> IMP 5 (the NCC)

# UDP ports: 32xNN = IMP end of a host link, 33xNN = host end, 34xNN = modem line
def p_imp_host(imp):  return 32000 + imp         # IMP's hiN link, local
def p_host_imp(imp):  return 32000 + 100 + imp   # the host's 'imp' link, local
def p_modem(imp, line=1):                        # IMP's miN link, local
    return 32000 + 200 + imp + 100 * (line - 1)

ORDER = ['imp1', 'imp2', 'imp5', 'v6', 'bsd']


def simh_binary(kind):
    """Path of the simulator binary: env override, testbed/bin/, or the known builds."""
    env = os.environ.get('TB_H316' if kind == 'h316' else 'TB_PDP11')
    cands = [env] if env else []
    cands += [os.path.join(HERE, 'bin', kind)]
    if kind == 'h316':
        cands.append(os.path.expanduser(
            '~/Documents/x5/arpanet2/arpanet-zoo/run/ext/open-simh/BIN/h316'))
    else:
        cands.append(os.path.expanduser(
            '~/Documents/x5/pidp11/v6ncp/development/work/simh/pdp11-imp'))
    for c in cands:
        if c and os.path.exists(c):
            return c
    sys.exit('cannot find the %s simulator (set TB_H316/TB_PDP11 or testbed/bin/%s)'
             % (kind, kind))


# --- ini generation ---------------------------------------------------------

def imp_ini(name):
    """simh script for one of the H316 IMPs."""
    imp = {v: k for k, v in IMP_NAMES.items()}[name]
    o = ['; NCP-211BSD test bed -- %s: H316 IMP %d' % (name, imp),
         'do %s' % os.path.join(IMP_DIR, 'impconfig.simh'),
         'set imp num=%d' % imp,
         'do %s' % os.path.join(IMP_DIR, 'impcode.simh'),
         '; HOST34 (001005): 177774 = 3 modem lines / 4 host interfaces (same split as',
         '; the arpanet-zoo IMPs: 4-host mode, host 0 = hi1, line 1 = mi1)',
         'dep 1005 177774',
         '; IMP 3050 patches, as the arpanet-zoo / tenex-zoo net/imp.sh:',
         ';  (1) IMP reports to a non-existent host instead of the NCC',
         'dep 3623 000000',
         ';  (2) hand on stacked priority messages in order (lost RFCs)',
         'dep 6512 101000',
         'set hi1 disabled']
    for node, cfg in HOSTS.items():
        if cfg['imp'] != imp:
            continue
        idx = cfg['host'] + 1
        o.append('; host %d: %s' % (cfg['host'], node.upper()))
        o.append('set hi%d enabled' % idx)
        if node == 'bsd':
            o.append('; 2.11BSD (if_imp) uses 96-bit leaders: H316 converts to the IMP\'s short leader')
            o.append('set hi%d convert' % idx)
        o.append('attach -u hi%d %d:127.0.0.1:%d' % (idx, p_imp_host(imp), p_host_imp(imp)))
    for (a, al), (b, bl) in LINKS:
        if imp == a:
            line, peer, pline = al, b, bl
        elif imp == b:
            line, peer, pline = bl, a, al
        else:
            continue
        o.append('; modem line %d to IMP %d (its line %d)' % (line, peer, pline))
        o.append('set mi%d enabled' % line)
        o.append('attach -u mi%d %d:127.0.0.1:%d'
                 % (line, p_modem(imp, line), p_modem(peer, pline)))
    if os.environ.get('TB_IMP_DEBUG'):
        o += ['set debug stderr', 'set hi1 debug=WARN;UDP;IO;MSG', 'set mi1 debug=WARN;UDP']
    o.append('; spare time: sleep in the background loop; 15M instr/sec')
    o.append('set cpu idle=03360')
    o.append('dep cpu idleips 15000000')
    o.append('go')
    return '\n'.join(o) + '\n'


def v6_ini():
    imp = HOSTS['v6']['imp']
    return '\n'.join([
        '; NCP-211BSD test bed -- Unix V6 host, IMP %d host %d (host number %d)'
        % (imp, HOSTS['v6']['host'], HOSTS['v6']['host'] * 64 + imp),
        'set quiet',
        'set xq disabled',
        'set cpu 11/45',
        'set cpu idle',
        'set rl0 rl02',
        'att rl0 %s' % os.path.join(RUN, 'v6', 'v6.dsk'),
        'set imp enabled',
        'att imp %d:127.0.0.1:%d' % (p_host_imp(imp), p_imp_host(imp)),
        'd sr 1',
        'boot rl0',
    ]) + '\n'


def bsd_ini():
    imp = HOSTS['bsd']['imp']
    return '\n'.join([
        '; NCP-211BSD test bed -- 2.11BSD host, IMP %d host %d (host number %d)'
        % (imp, HOSTS['bsd']['host'], HOSTS['bsd']['host'] * 64 + imp),
        'set quiet',
        'set xq disabled',
        'set cpu 11/70 4096K fpp idle',
        'set clk 60hz',
        'set tto 8b',
        'set dz enabled',
        'set dz lines=8',
        'set dz 7b',
        'attach dz 4000',
        'set dz vector=310',
        'set rq enabled',
        'set rq0 rauser=1000',
        'att rq0 %s' % os.path.join(RUN, 'bsd', 'bsd211.dsk'),
        'set imp enabled',
        'att imp %d:127.0.0.1:%d' % (p_host_imp(imp), p_imp_host(imp)),
        'boot rq0',
    ]) + '\n'


# host node -> its disk image file in images/ (the downloaded, never written
# image) - the simulators attach a fresh COPY of it in run/<node>/
HOST_IMAGE = {'v6': 'v6.dsk', 'bsd': 'bsd211.dsk'}


def fresh_image(name):
    """Copy the downloaded image images/<file> to run/<name>/<file>.

    The simulators write to the run/ copy only; the images/ file stays the
    downloaded, sha-verified original.  `make start` (tui.run) calls this for
    every host on every start, so the demo always boots a clean copy - the
    state left behind by earlier runs (or by a Ctrl-Q, which kills the
    simulators like pulling the plug: fs dirty, fsck at the next boot) never
    carries over.
    """
    f = HOST_IMAGE.get(name)
    if not f:
        return
    src = os.path.join(IMAGES, f)
    dst = os.path.join(RUN, name, f)
    if not os.path.exists(src):
        return
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copyfile(src, dst)


def node_ini(name):
    if name in IMP_NAMES.values():
        return imp_ini(name)
    if name == 'v6':
        return v6_ini()
    if name == 'bsd':
        return bsd_ini()
    raise KeyError(name)


def node_cmd(name):
    """The shell command tmux runs for a node (simh keeps the pane tty as its
    console: do NOT pipe it, or simh stops watching the tty for its ^E WRU).
    The console is copied to console.log with tmux pipe-pane in up()."""
    simh = simh_binary('h316' if name in IMP_NAMES.values() else 'pdp11')
    return '%s %s' % (shlex.quote(simh), shlex.quote(name + '.ini'))


# --- tmux helpers ------------------------------------------------------------

def tmux(*args):
    return subprocess.run(['tmux', '-S', SOCK] + list(args), capture_output=True, text=True)


def session_up():
    return tmux('has-session', '-t', SESSION).returncode == 0


def window_exists(name):
    if not session_up():
        return False
    r = tmux('list-windows', '-t', SESSION, '-F', '#{window_name}')
    return name in (r.stdout or '').split()


def _nodedir(name):
    d = os.path.join(RUN, name)
    os.makedirs(d, exist_ok=True)
    return d


def gen(verbose=True):
    os.makedirs(RUN, exist_ok=True)
    for name in ORDER:
        d = _nodedir(name)
        p = os.path.join(d, name + '.ini')
        with open(p, 'w') as f:
            f.write(node_ini(name))
        if verbose:
            print('wrote', os.path.relpath(p, HERE))


def up(names, wait=0.4):
    os.makedirs(RUN, exist_ok=True)
    for name in names:
        if window_exists(name):
            print('%s: already running' % name)
            continue
        # the tmux debugging launcher: use the run/ copy if there is one
        # (an edited disk survives a down/up); make start always refreshes it
        f = HOST_IMAGE.get(name)
        if f and not os.path.exists(os.path.join(RUN, name, f)):
            fresh_image(name)
        d = _nodedir(name)
        cmd = node_cmd(name)
        if not session_up():
            r = tmux('new-session', '-d', '-s', SESSION, '-n', name,
                     '-x', '220', '-y', '50', '-c', d, cmd)
            tmux('set-option', '-t', SESSION, 'remain-on-exit', 'on')
            tmux('set-option', '-t', SESSION, 'history-limit', '50000')
        else:
            r = tmux('new-window', '-t', SESSION, '-n', name, '-c', d, cmd)
        if r.returncode:
            print('%s: could not start: %s' % (name, (r.stderr or '').strip()))
        else:
            log = os.path.join(d, 'console.log')
            tmux('pipe-pane', '-t', '%s:%s' % (SESSION, name), '-o',
                 'cat >> %s' % shlex.quote(log))
            print('%s: started' % name)
        time.sleep(wait)


def _print_node(name):
    if not window_exists(name):
        print('%-5s -- stopped' % name)
        return
    r = tmux('capture-pane', '-p', '-t', '%s:%s' % (SESSION, name))
    lines = [l for l in (r.stdout or '').splitlines() if l.strip()]
    last = lines[-1].strip() if lines else ''
    print('%-5s up   %s' % (name, last[:100]))


def _down(name):
    if not window_exists(name):
        return False
    wru = '\005'   # simh's WRU/intr char is ^E for both H316 and pdp11
    tmux('send-keys', '-t', '%s:%s' % (SESSION, name), '-l', wru)
    time.sleep(0.25)
    tmux('send-keys', '-t', '%s:%s' % (SESSION, name), '-l', 'q')
    tmux('send-keys', '-t', '%s:%s' % (SESSION, name), 'Enter')
    for _ in range(20):
        if not window_exists(name):
            return True
        time.sleep(0.1)
    tmux('kill-window', '-t', '%s:%s' % (SESSION, name))
    return True


def down(names):
    for name in names:
        if _down(name):
            print('%s: stopped' % name)
        else:
            print('%s: not running' % name)


def status(names):
    for name in names:
        _print_node(name)


def send(name, text):
    tmux('send-keys', '-t', '%s:%s' % (SESSION, name), '-l', text)
    tmux('send-keys', '-t', '%s:%s' % (SESSION, name), 'Enter')


def tail(name, n=40):
    r = tmux('capture-pane', '-p', '-t', '%s:%s' % (SESSION, name), '-S', '-%d' % n)
    return r.stdout or ''


def wait_for(name, pattern, timeout=30):
    """Poll the node's pane until PATTERN (regex) appears; return the text."""
    rx = re.compile(pattern)
    end = time.time() + timeout
    buf = ''
    while time.time() < end:
        buf = tail(name, 400)
        if rx.search(buf):
            return buf
        time.sleep(0.3)
    print('wait_for %s /%s/ timed out after %ds; last lines:' % (name, pattern, timeout))
    print('\n'.join(tail(name, 15).splitlines()[-15:]))
    return None


def v6_boot():
    """Type the V6 boot sequence on the v6 console: kernel name, login, daemons.

    Note: tmux capture-pane strips trailing spaces, so match without them
    ('login:', and a prompt line that is just '#').
    """
    if wait_for('v6', r'!', timeout=120) is None:
        return
    send('v6', 'rlnew')
    if wait_for('v6', r'login:', timeout=120) is None:
        return
    send('v6', 'root')
    if wait_for('v6', r'(?m)^#\s*$', timeout=60) is None:
        return
    send('v6', '/usr/net/etc/smalldaemon &')
    # the daemon's message is followed by a flood of #ncw console lines
    # (op=5 ...) which pushes it out of the tmux scrollback at once (the
    # window holds only ~600 lines): watch the console log file instead
    clog = os.path.join(RUN, 'v6', 'console.log')

    def _dcount():
        try:
            return open(clog, errors='ignore').read().count('Daemon process number')
        except OSError:
            return 0
    n0 = _dcount()
    end = time.time() + 120
    while time.time() < end:
        if _dcount() > n0:
            break
        time.sleep(0.3)
    send('v6', '/usr/net/etc/ftpsvr &')
    send('v6', '/usr/net/etc/svrtel &')
    send('v6', '/usr/net/etc/srvrtelnet &')
    time.sleep(1)
    print('v6: boot sequence sent')


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    sub.add_parser('gen')
    p = sub.add_parser('up'); p.add_argument('names', nargs='*')
    p = sub.add_parser('down'); p.add_argument('names', nargs='*')
    p = sub.add_parser('status'); p.add_argument('names', nargs='*')
    p = sub.add_parser('tail'); p.add_argument('name'); p.add_argument('-n', type=int, default=40)
    p = sub.add_parser('send'); p.add_argument('name'); p.add_argument('text', nargs='+')
    p = sub.add_parser('console'); p.add_argument('name', nargs='?')
    p = sub.add_parser('log'); p.add_argument('name'); p.add_argument('n', nargs='?', type=int, default=40)
    sub.add_parser('v6boot')
    a = ap.parse_args()
    if a.cmd == 'gen':
        gen()
    elif a.cmd == 'up':
        gen(verbose=False)
        up(a.names or ORDER)
    elif a.cmd == 'down':
        down(a.names or list(reversed(ORDER)))
    elif a.cmd == 'status':
        status(a.names or ORDER)
    elif a.cmd == 'tail':
        print(tail(a.name, a.n))
    elif a.cmd == 'send':
        send(a.name, ' '.join(a.text))
    elif a.cmd == 'console':
        if a.name:
            tmux('select-window', '-t', '%s:%s' % (SESSION, a.name))
        os.execvp('tmux', ['tmux', '-S', SOCK, 'attach', '-t', SESSION])
    elif a.cmd == 'log':
        pth = os.path.join(RUN, a.name, 'console.log')
        lines = open(pth, errors='replace').read().splitlines()
        print('\n'.join(lines[-a.n:]))
    elif a.cmd == 'v6boot':
        v6_boot()


if __name__ == '__main__':
    main()
