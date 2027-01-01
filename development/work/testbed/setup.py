#!/usr/bin/env python3
"""ncp-211bsd test bed - setup: the disk images and the simulators.

    python3 development/work/testbed/setup.py      (or: make)

1. Disk images: downloads the two disk images (gzip) from
   https://obsolescence.dev/pidp11/ into development/work/testbed/images/:

       bsd211.dsk   <- ncp-211bsd.gzip    the 2.11BSD host, with the NCP suite
       v6.dsk       <- ncp-unix-v6.gzip   the Unix V6 host

   The sha256 of the decompressed image is compared with release/images.txt.
   If it differs the script only WARNS (the image on the server is probably
   newer than this repo) and carries on.

2. Simulators: downloads the Open SIMH source at the pinned commit, applies
   release/simh/*.patch, builds bin/pdp11 (PDP-11 with the ACC LH-DH/11 IMP
   device) and bin/h316 (the H316 IMP simulator).
"""
import gzip
import hashlib
import os
import shutil
import subprocess
import sys
import tarfile
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
IMAGES = os.path.join(HERE, 'images')
BINDIR = os.path.join(HERE, 'bin')
SIMHDIR = os.path.join(HERE, 'simh-build')
MANIFEST = os.path.join(REPO, 'release', 'images.txt')
PATCHDIR = os.path.join(REPO, 'release', 'simh')

URL_BASE = os.environ.get('TB_IMAGE_URL', 'https://obsolescence.dev/pidp11/')
if not URL_BASE.endswith('/'):
    URL_BASE += '/'

SIMH_COMMIT = '87eb7d5e96f9ce0ee6ac183e20160e5c486b0712'
SIMH_URL = 'https://github.com/open-simh/simh/archive/%s.tar.gz' % SIMH_COMMIT
PATCHES = ['pdp11-ii.patch', 'pdp11-imp.patch', 'h316-zoo.patch']


def have(tool):
    return shutil.which(tool) is not None


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''):
            h.update(chunk)
    return h.hexdigest()


def read_manifest():
    rows = []
    with open(MANIFEST) as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith('#'):
                continue
            p = line.split()
            rows.append(dict(file=p[0], archive=p[1], sha=p[2], date=p[3]))
    return rows


def check_sha(path, row):
    got = sha256_file(path)
    if got == row['sha']:
        print('  %s: sha256 matches release/images.txt (%s)' % (row['file'], row['date']))
        return True
    print('  WARNING: %s: sha256 %s' % (row['file'], got))
    print('           differs from release/images.txt: %s (%s)' % (row['sha'], row['date']))
    print('           the image on the server is probably newer than this repo - continuing.')
    return False


def download(url, dest):
    print('  downloading %s' % url)
    got = 0
    try:
        with urllib.request.urlopen(url, timeout=120) as r, open(dest, 'wb') as out:
            total = int(r.headers.get('Content-Length') or 0)
            while True:
                chunk = r.read(1 << 20)
                if not chunk:
                    break
                out.write(chunk)
                got += len(chunk)
                if total and sys.stdout.isatty():
                    sys.stdout.write('\r  %5.1f%% of %.1f MB' % (100.0 * got / total, total / 1e6))
                    sys.stdout.flush()
            if total and sys.stdout.isatty():
                sys.stdout.write('\n')
    except Exception as ex:
        print('  could not download: %s' % ex)
        try:
            os.unlink(dest)
        except OSError:
            pass
        return False
    print('  got %.1f MB' % (got / 1e6))
    return True


def get_images():
    print('disk images (from %s)' % URL_BASE)
    os.makedirs(IMAGES, exist_ok=True)
    ok = True
    for row in read_manifest():
        path = os.path.join(IMAGES, row['file'])
        if os.path.exists(path):
            if sha256_file(path) == row['sha']:
                print('  %s: already present, sha256 matches release/images.txt (%s)'
                      % (row['file'], row['date']))
                continue
            # the images/ file is the downloaded original - the simulators
            # only ever write to a copy (run/<node>/).  A local image that
            # does not match the manifest is stale (an older working disk)
            # or has been modified: fetch it again.
            print('  %s: local image does not match release/images.txt - downloading it again'
                  % row['file'])
        tmp = os.path.join(IMAGES, row['archive'])
        if not download(URL_BASE + row['archive'], tmp):
            ok = False
            continue
        try:
            with gzip.open(tmp, 'rb') as gz, open(path, 'wb') as out:
                shutil.copyfileobj(gz, out, 1 << 20)
        except Exception as ex:
            print('  %s: could not gunzip: %s' % (row['archive'], ex))
            os.unlink(path)
            os.unlink(tmp)
            ok = False
            continue
        os.unlink(tmp)
        print('  %s: unpacked, %.1f MB' % (row['file'], os.path.getsize(path) / 1e6))
        check_sha(path, row)
    return ok


def build_simh():
    print('simulators (open-simh %s + the IMP patches)' % SIMH_COMMIT[:8])
    pdp = os.path.join(BINDIR, 'pdp11')
    h316 = os.path.join(BINDIR, 'h316')
    if os.path.exists(pdp) and os.path.exists(h316):
        print('  bin/pdp11 and bin/h316: already built')
        return True
    for tool in ('cc', 'make'):
        if not have(tool):
            print('  ERROR: %s is not installed - a C compiler and make are needed')
            print('         to build the simulators (e.g. sudo apt install build-essential).')
            return False
    if have('patch'):
        patcher = ['patch', '-p1', '--batch', '-i']
    elif have('git'):
        patcher = ['git', 'apply']
    else:
        print('  ERROR: patch (or git) is needed to apply the simulator patches.')
        return False

    os.makedirs(BINDIR, exist_ok=True)
    if os.path.isdir(SIMHDIR):
        shutil.rmtree(SIMHDIR)
    os.makedirs(SIMHDIR)
    tgz = os.path.join(SIMHDIR, 'simh.tar.gz')
    if not download(SIMH_URL, tgz):
        return False
    print('  unpacking ...')
    with tarfile.open(tgz, 'r:gz') as t:
        try:
            t.extractall(SIMHDIR, filter='data')
        except TypeError:
            t.extractall(SIMHDIR)
    os.unlink(tgz)
    srcs = [d for d in os.listdir(SIMHDIR) if os.path.isdir(os.path.join(SIMHDIR, d))]
    if len(srcs) != 1:
        print('  ERROR: unexpected source tree: %s' % srcs)
        return False
    src = os.path.join(SIMHDIR, srcs[0])

    for p in PATCHES:
        print('  applying %s' % p)
        r = subprocess.run(patcher + [os.path.join(PATCHDIR, p)], cwd=src)
        if r.returncode != 0:
            print('  ERROR: %s did not apply' % p)
            return False

    # h316-zoo.patch adds H316/h316_ncc.c to CMakeLists.txt but not to the
    # legacy makefile's H316 source list (the arpanet-zoo tree has it there) -
    # add it, or the h316 link fails on tty1_int_pending / ncc_dev.
    mk = os.path.join(src, 'makefile')
    with open(mk, 'rb') as f:
        s = f.read()
    if b'h316_ncc.c' not in s:
        old = b'${H316D}/h316_udp.c\r\n'
        new = b'${H316D}/h316_udp.c \\\r\n\t${H316D}/h316_ncc.c\r\n'
        if old not in s:
            print('  ERROR: cannot find the H316 source list in makefile')
            return False
        s = s.replace(old, new, 1)
        with open(mk, 'wb') as f:
            f.write(s)
        print('  makefile: added H316/h316_ncc.c to the H316 sources')

    for target in ('pdp11', 'h316'):
        print('  building %s (this takes a couple of minutes) ...' % target)
        sys.stdout.flush()
        r = subprocess.run(['make', target, 'TESTS=0'], cwd=src)
        if r.returncode != 0:
            print('  ERROR: make %s failed' % target)
            return False
        b = os.path.join(src, 'BIN', target)
        if not os.path.exists(b):
            print('  ERROR: %s was not built (no BIN/%s)' % (target, target))
            return False
        shutil.copy2(b, os.path.join(BINDIR, target))
        print('  bin/%s: %.2f MB' % (target, os.path.getsize(b) / 1e6))
    return True


def main():
    print('ncp-211bsd - test bed setup')
    print()
    if not have('tmux'):
        print('note: tmux is not installed - only the tb.py debugging launcher')
        print('      uses it; `make start` does not need it.')
        print()
    img = get_images()
    print()
    sim = build_simh()
    print()
    if sim and img:
        print('the test bed is ready.  Now run:   make start')
    elif sim:
        print('simulators are built, but disk images could not be fetched.')
        print('Run `make` again when obsolescence.dev is reachable.')
        sys.exit(1)
    else:
        print('the build did not complete - fix the above and run `make` again.')
        sys.exit(1)


if __name__ == '__main__':
    main()
