/* teld - inbound telnet server for 2.11BSD over ncpd2
 *
 *   usage: teld [lskt]        (default lskt 1)
 *
 * Connects to /tmp/ncpsock and sends "S <lskt>\n": ncpd2 hands any inbound
 * NCP connection for that socket (the V6's `tn 41 1` user telnet) to this
 * fd.  teld opens a pty, runs /bin/login on the slave and shuttles bytes
 * between the NCP connection and the pty master.  The V6 tn is a raw byte
 * pipe (no telnet option negotiation), so no protocol handling is needed.
 *
 * After a session ends teld re-arms itself: it connects again and waits for
 * the next inbound connection, so one `teld &` serves all V6 logins.
 */
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/time.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <fcntl.h>

int ctl;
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

main(argc, argv)
int argc;
char **argv;
{
	int pm, ps, n, k, child, i, j, m, nfirst;
	char req[40];
	char cbuf[1024];
	char first[1024];
	fd_set rf;
	struct timeval tv;

	if (argc > 1)
		sprintf(req, "S %s\n", argv[1]);
	else
		strcpy(req, "S 1\n");

	for (;;) {
		ctl = conn();
		write(ctl, req, strlen(req));

		/* ncpd swallows anything written while the session is still
		   only a listener (S_LISTEN) entry: wait for the first bytes
		   from the V6 (the user's first typing) before starting
		   login, or its prompt would be lost. */
		n = read(ctl, buf, sizeof(buf));
		if (n <= 0) {
			close(ctl);
			exit(0);
		}

		pm = open("/dev/ptyp0", 2);
		if (pm < 0) {
			perror("/dev/ptyp0");
			exit(1);
		}
		child = fork();
		if (child == 0) {
			close(ctl);
			setpgrp();
			close(pm);
			/* the 2.11BSD telnetd pty setup: drop the console
			   controlling tty (TIOCNOTTY on /dev/tty), then open
			   the slave - it becomes our controlling terminal
			   (login's getpass wants /dev/tty to be the pty, not
			   the console).  TIOCNOTTY also clears the process
			   group, which is what ttyopen() requires for the
			   new ctty (p_pgrp == 0). */
			ps = open("/dev/tty", 2);
			if (ps >= 0) {
				ioctl(ps, TIOCNOTTY, 0);
				close(ps);
			}
			ps = open("/dev/ttyp0", 2);
			if (ps < 0) {
				perror("/dev/ttyp0");
				exit(1);
			}
			/* telnetd does this before re-opening the slave:
			   vhangup the tty so the reopened slave can become
			   our controlling tty (a fresh pty still carries
			   the previous session's pgrp) */
			signal(SIGHUP, SIG_IGN);
			vhangup();
			signal(SIGHUP, SIG_DFL);
			ps = open("/dev/ttyp0", 2);
			if (ps < 0) {
				perror("/dev/ttyp0");
				exit(1);
			}
			dup2(ps, 0);
			dup2(ps, 1);
			dup2(ps, 2);
			if (ps > 2)
				close(ps);
			execl("/bin/login", "login", 0);
			execl("/bin/sh", "sh", 0);
			perror("exec");
			exit(1);
		}
		/* Do NOT write the first chunk to the pty yet: login flushes
		   the tty input in its TIOCSETP startup (TIOCSETP flushes
		   FREAD) and would lose the first bytes (we saw the user name
		   arrive as "oot").  Hold it and deliver it after login's
		   prompt shows up. */
		nfirst = 0;
		for (m = 0; m < n; m++)
			if (buf[m] != '\r' && buf[m] != 0)
				first[nfirst++] = buf[m];
		for (;;) {
			FD_ZERO(&rf);
			FD_SET(ctl, &rf);
			FD_SET(pm, &rf);
			tv.tv_sec = 3600;
			tv.tv_usec = 0;
			n = select((pm > ctl ? pm : ctl) + 1, &rf, 0, 0, &tv);
			if (n <= 0)
				break;
			if (FD_ISSET(ctl, &rf)) {
				k = read(ctl, buf, sizeof(buf));
				if (k <= 0)
					break;
				/* the V6 tn sends CR LF for a newline (it
				   duplicates a CR into CR LF): drop the CRs or
				   login sees "root\r" as the user name and
				   never matches /etc/passwd */
				j = 0;
				for (m = 0; m < k; m++)
					if (buf[m] != '\r' && buf[m] != 0)
						cbuf[j++] = buf[m];
				if (j)
					write(pm, cbuf, j);
			}
			if (FD_ISSET(pm, &rf)) {
				k = read(pm, buf, sizeof(buf));
				if (k <= 0)
					break;
				write(ctl, buf, k);
				if (k >= sizeof(buf))
					k = sizeof(buf) - 1;
				buf[k] = 0;
				if (nfirst && strstr(buf, "login:")) {
					/* login's prompt is out: the TIOCSETP
					   flush is done, feed it the chunk
					   we held back */
					write(pm, first, nfirst);
					nfirst = 0;
				}
			}
		}
		kill(child, 9);
		close(pm);
		close(ctl);
		/* loop: arm another listener for the next login */
	}
}
