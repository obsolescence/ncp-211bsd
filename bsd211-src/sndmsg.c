/* sndmsg - network mail sender for 2.11BSD (NCP via ncpd2)
 *
 *   usage: sndmsg user [host]         (default host 10.0.0.40)
 *
 * Speaks to the remote host's FTP server (lskt 3) the same way the V6's
 * own mailer does:  on connect read the 300 greeting; send "mail <user>";
 * read "350 Enter Mail, end by a line with only '.'"; send the message
 * lines (CR LF each); send "."; read "256 Mail Delivered".
 * The message is read from stdin; end it with a '.' line or EOF (^D).
 */
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <stdio.h>
#include <string.h>

int ctl;
char line[256];
char buf[512];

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

/* read one reply line (up to \n); returns length, -1 on EOF */
getreply(l, max)
char *l;
int max;
{
	int n, k;

	k = 0;
	for (;;) {
		n = read(ctl, &buf[0], 1);
		if (n <= 0)
			return -1;
		if (buf[0] == '\r')
			continue;
		if (buf[0] == '\n') {
			l[k] = 0;
			return k;
		}
		if (k < max - 1)
			l[k++] = buf[0];
	}
}

code3(l)
char *l;
{
	return (l[0] - '0') * 100 + (l[1] - '0') * 10 + (l[2] - '0');
}

main(argc, argv)
int argc;
char **argv;
{
	char cmd[300], *user, *host = "10.0.0.40";
	int n, c;

	if (argc < 2) {
		printf("usage: sndmsg user [host]\n");
		exit(1);
	}
	user = argv[1];
	if (argc > 2)
		host = argv[2];
	ctl = conn();
	sprintf(cmd, "3 %s\n", host);
	write(ctl, cmd, strlen(cmd));

	/* greeting: wait for a line whose code is not 3xx-weird; print all */
	for (;;) {
		n = getreply(line, sizeof(line));
		if (n < 0) {
			printf("connection closed\n");
			exit(1);
		}
		printf("%s\n", line);
		if (line[0] >= '0' && line[0] <= '9')
			break;
	}

	sprintf(cmd, "mail %s\r\n", user);
	write(ctl, cmd, strlen(cmd));
	for (;;) {
		n = getreply(line, sizeof(line));
		if (n < 0) {
			printf("connection closed\n");
			exit(1);
		}
		printf("%s\n", line);
		c = code3(line);
		if (c == 350)
			break;
		if (c >= 400)
			exit(1);
	}

	for (;;) {
		if (!fgets(line, sizeof(line), stdin))
			break;
		n = strlen(line);
		while (n > 0 && (line[n-1] == '\n' || line[n-1] == '\r'))
			line[--n] = 0;
		if (line[0] == '.' && line[1] == 0)
			break;
		write(ctl, line, n);
		write(ctl, "\r\n", 2);
	}
	write(ctl, ".\r\n", 3);

	for (;;) {
		n = getreply(line, sizeof(line));
		if (n < 0) {
			printf("connection closed\n");
			exit(0);
		}
		printf("%s\n", line);
		if (line[0] >= '0' && line[0] <= '9')
			break;
	}
	exit(0);
}
