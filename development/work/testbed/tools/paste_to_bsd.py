#!/usr/bin/env python3
"""Paste a host file into the 2.11BSD tmux pane (console 'cat > target').

The 2.11BSD console quirk: a ';' right before a newline is eaten, so every
line ending in ';' gets a trailing space in the paste copy.

The console is slow: after paste-buffer we wait until the pane is quiet
(the stream of pasted lines has stopped), then send ^D and wait for '#'.

usage: paste_to_bsd.py <local-file> <remote-path>
"""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
SOCK = os.path.join(HERE, '..', 'run', 'tb.sock')
TARGET = 'tb:bsd'


def tmux(*args):
    return subprocess.run(['tmux', '-S', SOCK] + list(args), check=False,
                          capture_output=True, text=True)


def capture():
    return tmux('capture-pane', '-p', '-t', TARGET).stdout


def lastline():
    lines = [l for l in capture().splitlines() if l.strip()]
    return lines[-1].strip() if lines else ''


def wait_quiet(quiet=4, timeout=300):
    t0 = time.time()
    last = None
    stable = 0
    while time.time() - t0 < timeout:
        time.sleep(1)
        cur = capture()
        if cur == last:
            stable += 1
        else:
            stable = 0
            last = cur
        if stable >= quiet:
            return True
    return False


def wait_prompt(timeout=60):
    t0 = time.time()
    while time.time() - t0 < timeout:
        time.sleep(1)
        if lastline().startswith('#'):
            return True
    return False


def main():
    local = sys.argv[1]
    remote = sys.argv[2]

    src = open(local).read().splitlines(keepends=True)
    out = []
    for ln in src:
        if ln.endswith('\n') and ln.rstrip('\n').endswith(';'):
            ln = ln[:-1] + ' \n'
        out.append(ln)
    pastefile = local + '.paste'
    open(pastefile, 'w').write(''.join(out))

    if not lastline().startswith('#'):
        print('paste_to_bsd: prompt not visible, last line:', repr(lastline()))
        sys.exit(1)
    tmux('send-keys', '-t', TARGET, 'cat > ' + remote, 'Enter')
    time.sleep(0.7)
    tmux('load-buffer', pastefile)
    tmux('paste-buffer', '-t', TARGET)
    if not wait_quiet():
        print('paste_to_bsd: pane never went quiet')
        sys.exit(1)
    tmux('send-keys', '-t', TARGET, 'C-d')
    if not wait_prompt():
        print('paste_to_bsd: no prompt after ^D, last line:', repr(lastline()))
        sys.exit(1)
    print('pasted', local, '->', remote, '(%d bytes)' % os.path.getsize(local))


if __name__ == '__main__':
    main()
