/* ftp - FTP client for 2.11BSD over ncpd2 (/tmp/ncpsock)
 *
 *   usage: ftp [host]           (default host 10.0.0.40)
 *
 * The control connection is lskt 3 (the V6's srvrftp).  For the data
 * connection a second /tmp/ncpsock connection is made with request "L\n"
 * (the waiter): the V6 opens its data connection itself (its RELATIVE|
 * DIRECT open arrives as a bare str) and ncpd2 hands it to the waiter.
 *
 * Commands (like the V6 userftp):
 *   ls [arg]            LIST  (listing to the terminal)
 *   get file [lfile]    RETR
 *   put file [rfile]    STOR
 *   delete file         DELE
 *   cd dir              CWD
 *   ascii / binary      TYPE A / TYPE I
 *   user name / pass pw
 *   quote text          send a raw command line
 *   bye
 */
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/time.h>
#include <stdio.h>
#include <string.h>
#include <sgtty.h>
#include <signal.h>

int ctl, dw = -1;
char buf[1024];
char lbuf[256];
int llen;
int lastcode;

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

/* ctl bytes -> lines on stdout, tracking the numeric reply code */
scan(n)
int n;
{
	int i, c;
	char *p;

	for (i = 0; i < n; i++) {
		c = buf[i] & 0377;
		if (c == '\r')
			continue;
		if (c == '\n') {
			lbuf[llen] = 0;
			printf("%s\n", lbuf);
			lastcode = 0;
			p = lbuf;
			if (p[0] >= '0' && p[0] <= '9' && p[1] >= '0' &&
			    p[1] <= '9' && p[2] >= '0' && p[2] <= '9')
				lastcode = (p[0]-'0')*100 + (p[1]-'0')*10 +
				    p[2]-'0';
			llen = 0;
			continue;
		}
		if (llen < sizeof(lbuf) - 1)
			lbuf[llen++] = c;
	}
}

drain(secs)
int secs;
{
	fd_set rf;
	struct timeval tv;
	int n;

	for (;;) {
		FD_ZERO(&rf);
		FD_SET(ctl, &rf);
		tv.tv_sec = secs;
		tv.tv_usec = 0;
		n = select(ctl + 1, &rf, 0, 0, &tv);
		if (n <= 0)
			return;
		n = read(ctl, buf, sizeof(buf));
		if (n <= 0) {
			printf("** control connection closed\n");
			exit(0);
		}
		scan(n);
	}
}

openwait()
{
	int fd;

	fd = conn();
	write(fd, "L\n", 2);
	return fd;
}

/* receive a data transfer: data arrives on dw, written to fd `out`
   (1 = the terminal).  Returns the byte count. */
recv_xfer(out)
int out;
{
	fd_set rf;
	struct timeval tv;
	int n, k, m, total, done;

	total = 0;
	done = 0;
	while (!done) {
		FD_ZERO(&rf);
		FD_SET(ctl, &rf);
		if (dw >= 0)
			FD_SET(dw, &rf);
		m = ctl;
		if (dw > m)
			m = dw;
		tv.tv_sec = 120;
		tv.tv_usec = 0;
		n = select(m + 1, &rf, 0, 0, &tv);
		if (n <= 0) {
			printf("** timeout\n");
			break;
		}
		if (FD_ISSET(ctl, &rf)) {
			n = read(ctl, buf, sizeof(buf));
			if (n <= 0) {
				printf("** control connection closed\n");
				exit(0);
			}
			scan(n);
		}
		if (dw >= 0 && FD_ISSET(dw, &rf)) {
			k = read(dw, buf, sizeof(buf));
			if (k <= 0)
				done = 1;
			else {
				write(out, buf, k);
				total += k;
			}
		}
		if (lastcode >= 400)
			done = 1;
	}
	if (dw >= 0) {
		close(dw);
		dw = -1;
	}
	drain(2);
	return total;
}

/* send a data transfer: wait for the 250 on ctl (data connection is open
   by then), pump fd into dw, close dw (ncpd2 sends the CLS). */
send_xfer(fd)
int fd;
{
	fd_set rf;
	struct timeval tv;
	int n, k, total;

	total = 0;
	while (lastcode < 400 && lastcode != 250) {
		FD_ZERO(&rf);
		FD_SET(ctl, &rf);
		tv.tv_sec = 60;
		tv.tv_usec = 0;
		n = select(ctl + 1, &rf, 0, 0, &tv);
		if (n <= 0) {
			printf("** timeout\n");
			close(dw);
			dw = -1;
			return 0;
		}
		n = read(ctl, buf, sizeof(buf));
		if (n <= 0) {
			printf("** control connection closed\n");
			exit(0);
		}
		scan(n);
	}
	if (lastcode != 250) {
		close(dw);
		dw = -1;
		return 0;
	}
	while ((k = read(fd, buf, sizeof(buf))) > 0) {
		write(dw, buf, k);
		total += k;
	}
	close(dw);
	dw = -1;
	drain(5);
	return total;
}

char *
word(pp)
char **pp;
{
	char *p, *s;

	p = *pp;
	while (*p == ' ' || *p == '\t')
		p++;
	s = p;
	while (*p && *p != ' ' && *p != '\t')
		p++;
	if (*p) {
		*p = 0;
		p++;
	}
	*pp = p;
	return s;
}

main(argc, argv)
int argc;
char **argv;
{
	char line[200], cmd[300], req[80], *a, *w, *rem, *loc;
	char *host = "10.0.0.40";
	int fd, n, k;
	struct sgttyb sg, saved;

	setbuf(stdout, 0);
	if (argc > 1)
		host = argv[1];
	ctl = conn();
	sprintf(req, "3 %s\n", host);
	write(ctl, req, strlen(req));
	drain(5);

	printf("Username: ");
	if (!fgets(line, sizeof(line), stdin))
		exit(0);
	k = strlen(line);
	while (k > 0 && (line[k-1] == '\n' || line[k-1] == '\r'))
		line[--k] = 0;
	if (line[0]) {
		sprintf(cmd, "USER %s\r\n", line);
		write(ctl, cmd, strlen(cmd));
		drain(3);
	}
	if (lastcode == 330) {
		printf("Password: ");
		if (gtty(0, &sg) == 0) {
			saved = sg;
			sg.sg_flags &= ~ECHO;
			stty(0, &sg);
		}
		if (!fgets(line, sizeof(line), stdin)) {
			stty(0, &saved);
			exit(0);
		}
		stty(0, &saved);
		printf("\n");
		k = strlen(line);
		while (k > 0 && (line[k-1] == '\n' || line[k-1] == '\r'))
			line[--k] = 0;
		sprintf(cmd, "PASS %s\r\n", line);
		write(ctl, cmd, strlen(cmd));
		drain(3);
	}

	for (;;) {
		printf("ftp> ");
		if (!fgets(line, sizeof(line), stdin))
			break;
		k = strlen(line);
		while (k > 0 && (line[k-1] == '\n' || line[k-1] == '\r'))
			line[--k] = 0;
		a = line;
		w = word(&a);
		if (!w[0])
			continue;

		if (!strcmp(w, "ls") || !strcmp(w, "dir") ||
		    !strcmp(w, "list")) {
			lastcode = 0;
			dw = openwait();
			if (a[0])
				sprintf(cmd, "LIST %s\r\n", a);
			else
				strcpy(cmd, "LIST\r\n");
			write(ctl, cmd, strlen(cmd));
			n = recv_xfer(1);
			printf("%d bytes\n", n);
		} else if (!strcmp(w, "get") || !strcmp(w, "retr")) {
			rem = word(&a);
			if (!rem[0]) {
				printf("usage: get remote [local]\n");
				continue;
			}
			loc = word(&a);
			if (!loc[0]) {
				loc = strrchr(rem, '/');
				loc = loc ? loc + 1 : rem;
			}
			fd = creat(loc, 0644);
			if (fd < 0) {
				perror(loc);
				continue;
			}
			lastcode = 0;
			dw = openwait();
			sprintf(cmd, "RETR %s\r\n", rem);
			write(ctl, cmd, strlen(cmd));
			n = recv_xfer(fd);
			close(fd);
			printf("%d bytes\n", n);
		} else if (!strcmp(w, "put") || !strcmp(w, "stor")) {
			loc = word(&a);
			if (!loc[0]) {
				printf("usage: put local [remote]\n");
				continue;
			}
			rem = word(&a);
			if (!rem[0])
				rem = loc;
			fd = open(loc, 0);
			if (fd < 0) {
				perror(loc);
				continue;
			}
			lastcode = 0;
			dw = openwait();
			sprintf(cmd, "STOR %s\r\n", rem);
			write(ctl, cmd, strlen(cmd));
			n = send_xfer(fd);
			close(fd);
			printf("%d bytes\n", n);
		} else if (!strcmp(w, "delete") || !strcmp(w, "dele")) {
			if (!a[0]) {
				printf("usage: delete file\n");
				continue;
			}
			sprintf(cmd, "DELE %s\r\n", a);
			write(ctl, cmd, strlen(cmd));
			drain(3);
		} else if (!strcmp(w, "cd") || !strcmp(w, "cwd")) {
			if (!a[0]) {
				printf("usage: cd dir\n");
				continue;
			}
			sprintf(cmd, "CWD %s\r\n", a);
			write(ctl, cmd, strlen(cmd));
			drain(3);
		} else if (!strcmp(w, "user")) {
			sprintf(cmd, "USER %s\r\n", a);
			write(ctl, cmd, strlen(cmd));
			drain(3);
		} else if (!strcmp(w, "pass")) {
			sprintf(cmd, "PASS %s\r\n", a);
			write(ctl, cmd, strlen(cmd));
			drain(3);
		} else if (!strcmp(w, "ascii")) {
			strcpy(cmd, "TYPE A\r\n");
			write(ctl, cmd, strlen(cmd));
			drain(3);
		} else if (!strcmp(w, "binary") || !strcmp(w, "bin")) {
			strcpy(cmd, "TYPE I\r\n");
			write(ctl, cmd, strlen(cmd));
			drain(3);
		} else if (!strcmp(w, "quote") || !strcmp(w, "!")) {
			sprintf(cmd, "%s\r\n", a);
			write(ctl, cmd, strlen(cmd));
			drain(3);
		} else if (!strcmp(w, "bye") || !strcmp(w, "quit") ||
		    !strcmp(w, "end")) {
			strcpy(cmd, "BYE\r\n");
			write(ctl, cmd, strlen(cmd));
			drain(3);
			break;
		} else if (!strcmp(w, "help") || !strcmp(w, "?")) {
			printf("ls [arg] | get file [lfile] | put file [rfile] |\n");
			printf("delete file | cd dir | ascii | binary | user | pass |\n");
			printf("quote text | bye\n");
		} else
			printf("unknown command (try help)\n");
	}
	exit(0);
}
