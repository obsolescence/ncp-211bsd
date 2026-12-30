/* ftpd - FTP server for 2.11BSD over ncpd2 (V6 srvrftp-compatible)
 *
 *   usage: ftpd
 *
 * Connects to /tmp/ncpsock and sends "S 3\n": ncpd2 hands any inbound
 * NCP connection for socket 3 (the V6's userftp or its mailer) to this
 * fd.  Speaks the srvrftp command set the V6 clients expect:
 *   300 greeting, USER/PASS, TYPE, CWD, LIST, RETR, STOR, DELE, BYE, ...
 *
 * ncpd2 writes one NUL byte when the connection becomes active; it is
 * skipped (NULs are ignored everywhere in the command stream).
 */
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <fcntl.h>

int ctl;
int ascii = 1;		/* transfer mode: ascii (default) or image */
char buf[1024];

conn()
{
	int fd;
	struct sockaddr_un sa;

	fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0) {
		perror("socket");
		exit(1);
	}
	sa.sun_family = AF_UNIX;
	strcpy(sa.sun_path, "/tmp/ncpsock");
	if (connect(fd, &sa, sizeof(sa)) < 0) {
		perror("connect");
		exit(1);
	}
	return fd;
}

reply(s)
char *s;
{
	write(ctl, s, strlen(s));
}

dataopen(toff, moff)
int toff, moff;
{
	int fd;
	char t[8];

	fd = conn();
	t[0] = 'D';
	t[1] = ' ';
	t[2] = '0' + toff;
	t[3] = ' ';
	t[4] = '0' + moff;
	t[5] = '\n';
	write(fd, t, 6);
	return(fd);
}

getc_ctl()
{
	char c;
	int n;

	n = read(ctl, &c, 1);
	if (n <= 0)
		return(-1);
	return(c & 0377);
}

main()
{
	int c, k, i;
	char line[80];

	for (;;) {
		ctl = conn();
		write(ctl, "S 3\n", 4);

		/* wait for the activation NUL from ncpd2 (or any input) */
		if (read(ctl, buf, sizeof(buf)) <= 0) {
			close(ctl);
			exit(0);
		}

		reply("300 NOSC-SDL Unix Server FTP -- Hello!\r\n");

		k = 0;
		for (;;) {
			c = getc_ctl();
			if (c < 0)
				break;
			if (c == 0 || c == '\r')
				continue;
			if (c == '\n') {
				line[k] = 0;
				k = 0;
				if (line[0] == 'b' && !strncmp(line, "bye", 3)) {
					reply("231 Toodles, call again\r\n");
					break;
				}
				if (!strncmp(line, "user ", 5)) {
					reply("330 Enter PASS Command\r\n");
				} else if (!strncmp(line, "pass ", 5)) {
					reply("230 User Logged in\r\n");
				} else if (!strncmp(line, "type ", 5)) {
					i = line[5];
					if (i == 'a' || i == 'A')
						ascii = 1;
					else if (i == 'i' || i == 'I' || i == 'l' ||
						 i == 'L')
						ascii = 0;
					if (i == 'a' || i == 'i' || i == 'l' ||
					    i == 'A' || i == 'I' || i == 'L')
						reply("200 Last command flushed\r\n");
					else
						reply("506 Parameter unknown\r\n");
				} else if (!strncmp(line, "stat", 4)) {
					reply("100 No transfer in progress\r\n");
				} else if (!strncmp(line, "help", 4)) {
					reply("050-The following commands are accepted:\r\n");
					reply("USER PASS ACCT MAIL MLFL SOCK ABOR NOOP HELP BYE\r\n");
					reply("RETR STOR APPE DELE RNFR RNTO LIST NLST STAT ALLO\r\n");
					reply("REST TYPE MODE STRU BYTE XCWD\r\n");
					reply("050 Please send complaints/bugs to greep@Rand-Unix\r\n");
				} else if (!strncmp(line, "cwd ", 4) ||
					   !strncmp(line, "xcwd ", 5)) {
					reply("200 Working directory changed\r\n");
				} else if (!strcmpline(line, "noop") ||
					   !strcmpline(line, "acct") ||
					   !strcmpline(line, "sock") ||
					   !strcmpline(line, "allo") ||
					   !strcmpline(line, "rest")) {
					reply("200 Last command flushed\r\n");
				} else if (!strncmp(line, "list", 4) ||
					   !strncmp(line, "nlst", 4)) {
					reply("504 Action not possible just now\r\n");
				} else if (!strncmp(line, "mail ", 5)) {
					domail(line + 5);
				} else if (!strncmp(line, "retr ", 5)) {
					doretr(line + 5);
				} else if (!strncmp(line, "stor ", 5)) {
					dostor(line + 5);
				} else {
					reply("500 I never heard of that command before\r\n");
				}
				continue;
			}
			if (k < 78)
				line[k++] = (c >= 'A' && c <= 'Z') ? c + 'a' - 'A' : c;
		}
		close(ctl);
	}
}

strcmpline(l, w)
char *l, *w;
{
	int n;

	n = strlen(w);
	if (strncmp(l, w, n))
		return(1);
	return(l[n] == 0 || l[n] == ' ');
}

doretr(name)
char *name;
{
	int f, fd, k;
	char dbuf[512];

	f = open(name, 0);
	if (f < 0) {
		reply("450 I can't find this file\r\n");
		return;
	}
	reply("255 SOCK 1029\r\n");
	reply("250 File transfer started correctly\r\n");
	fd = dataopen(4, 5);
	while ((k = read(f, dbuf, sizeof(dbuf))) > 0)
		write(fd, dbuf, k);
	close(f);
	close(fd);
	reply("252 File transfer completed ok\r\n");
}

dostor(name)
char *name;
{
	int f, fd, k, i, j;
	char dbuf[512];

	f = creat(name, 0644);
	if (f < 0) {
		reply("451 This file is off limits to you\r\n");
		return;
	}
	reply("255 SOCK 1029\r\n");
	reply("250 File transfer started correctly\r\n");
	fd = dataopen(5, 4);
	while ((k = read(fd, dbuf, sizeof(dbuf))) > 0) {
		if (ascii) {
			/* the V6 sends CRLF: store lines LF */
			j = 0;
			for (i = 0; i < k; i++)
				if (dbuf[i] != '\r')
					dbuf[j++] = dbuf[i];
			if (j)
				write(f, dbuf, j);
		} else
			write(f, dbuf, k);
	}
	close(fd);
	close(f);
	reply("252 File transfer completed ok\r\n");
}

/* MAIL <user>: the V6 mailer (and userftp typed 'mail user') sends the
   text, ended by a line with only '.'; append it to the 2.11BSD mailbox. */
domail(user)
char *user;
{
	int f, k, i, c;
	char mline[512];
	char path[64];
	long now;
	char *ct;
	char *ctime();

	for (i = 0; user[i]; i++)
		if (user[i] == ' ' || user[i] == '\r') {
			user[i] = 0;
			break;
		}
	if (user[0] == 0) {
		reply("450 User Unknown\r\n");
		return;
	}
	sprintf(path, "/usr/spool/mail/%s", user);
	f = open(path, 1);
	if (f < 0)
		f = creat(path, 0600);
	if (f < 0) {
		reply("450 User Unknown\r\n");
		return;
	}
	lseek(f, 0L, 2);
	time(&now);
	ct = ctime(&now);
	write(f, "From ", 5);
	write(f, user, strlen(user));
	write(f, " ", 1);
	write(f, ct, strlen(ct) - 1);
	write(f, "\n", 1);
	reply("350 Enter Mail, end by a line with only '.'\r\n");
	for (;;) {
		k = 0;
		for (;;) {
			c = getc_ctl();
			if (c < 0)
				goto out;
			if (c == 0 || c == '\r')
				continue;
			if (c == '\n')
				break;
			if (k < 510)
				mline[k++] = c;
		}
		if (k == 1 && mline[0] == '.')
			break;
		write(f, mline, k);
		write(f, "\n", 1);
	}
out:
	close(f);
	reply("256 Mail Delivered \r\n");
}
