#!/usr/bin/env python3
"""Make testbed/images/v6.dsk from the ncp-unix-v6 release disk.

Take v6-illinois.dsk (the clean zoo disk) and set it up for the test bed:
  /usr/net/hnames      V6 40 / BSD211 41
  /dev/net/V6          char 0200,40   (host number 40 = IMP 40, host slot 0)
  /dev/net/BSD211      char 0200,41   (host number 41 = IMP 41, host slot 0)

The V6 NCP daemon reads hnames at start (which hosts to reset/track) and user
programs use it for name -> number; /dev/net/<NAME> is the device a program
opens to talk to that host (the kernel takes the minor number as the host
number, and open() intercepts major 0200 / 128).

Usage: make_v6_disk.py [--base FILE] [--out FILE]
Builds from the base disk every time (the writer leaks blocks on overwrite,
so we always start from a pristine copy and rebuild the free list at the end).
"""
import argparse
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, 'tools'))

from fsedit import V6FSW, IALLOC, IFCHR       # noqa: E402
from dumpfs import V6FS                        # noqa: E402
from rebuild_free import rebuild_free          # noqa: E402

HOSTS = [('V6', 40), ('BSD211', 41)]
IMAGES = os.path.join(HERE, 'images')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--base', default=os.path.join(IMAGES, 'v6-illinois.dsk'))
    ap.add_argument('--out', default=os.path.join(IMAGES, 'v6.dsk'))
    a = ap.parse_args()

    shutil.copyfile(a.base, a.out)
    fw = V6FSW(a.out)

    # /usr/net/hnames -- the test bed's two hosts
    netdir = fw.lookup('/usr/net')
    data = ''.join('%s %d\n' % (n, num) for n, num in HOSTS).encode()
    fw.create_file(netdir, 'hnames', data, mode=0o100644, uid=0, gid=0)
    print('hnames:', data.decode().replace('\n', ' | ').strip())

    # /dev/net/<NAME> char device nodes (IALLOC | IFCHR | 0666, addr0 = major<<8 | minor)
    devnet = fw.lookup('/dev/net')
    have = {nm for _, nm in fw.listdir(devnet)}
    for name, num in HOSTS:
        if name in have:
            print('dev/net/%s exists' % name)
            continue
        ino = fw.alloc_inode()
        fw.put_inode(ino, IALLOC | IFCHR | 0o666, 1, 0, 0, 0, [(0o200 << 8) | num] + [0] * 7)
        fw.add_dirent(devnet, name, ino)
        print('dev/net/%s -> inode %d, addr0 %o' % (name, ino, (0o200 << 8) | num))

    n = rebuild_free(fw)
    fw.save(a.out)
    print('rebuilt free list: %d free blocks -> %s' % (n, a.out))

    # verify with the reader
    fs = V6FS(a.out)
    print('hnames now:', fs.readfile(fs.lookup('/usr/net/hnames')).decode().replace('\n', ' | '))
    for name, num in HOSTS:
        i = fs.lookup('/dev/net/' + name)
        ino = fs.inode(i)
        print('  /dev/net/%s: mode %o, addr0 %o (major %o, minor %d)'
              % (name, ino['mode'], ino['addr'][0], ino['addr'][0] >> 8, ino['addr'][0] & 0xFF))


if __name__ == '__main__':
    main()
