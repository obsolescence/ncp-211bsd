# Makefile for the NCP suite on 2.11BSD (sources in /usr/src)
CC=cc

all: ncpd2 ncpc ftp sndmsg teld ftpd

ncpd2: ncpd2.c
	$(CC) -o ncpd2 ncpd2.c

ncpc: ncpc.c
	$(CC) -o ncpc ncpc.c

ftp: ftp.c
	$(CC) -o ftp ftp.c

sndmsg: sndmsg.c
	$(CC) -o sndmsg sndmsg.c

teld: teld.c
	$(CC) -o teld teld.c

ftpd: ftpd.c
	$(CC) -o ftpd ftpd.c
