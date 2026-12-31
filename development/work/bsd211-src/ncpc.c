/* ncpc - client for ncpd v0.1 (AF_UNIX front end)
 * usage: ncpc lskt [host]        (default host 10.0.0.40)
 * Connects to /tmp/ncpsock, sends "<lskt> <host>\n", then behaves like
 * ntel: stdin lines go up (CR LF appended), socket bytes go to stdout,
 * console ECHO is switched off while running, SIGINT restores it.
 */
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <stdio.h>
#include <sgtty.h>
#include <signal.h>

int c;
struct sgttyb saved_sg;

sigint() {
	stty(0, &saved_sg);
	exit(0);
}

main(argc, argv)
int argc;
char **argv;
{
	int k, lsock, pp;
	char line[200];
	char req[80];
	char buf[600];
	char *host = "10.0.0.40";
	struct sockaddr_un sa;
	struct sgttyb sg;

	if (argc < 2) {
		printf("usage: ncpc lskt [host]\n");
		exit(1);
	}
	lsock = atoi(argv[1]);
	if (argc > 2)
		host = argv[2];
	c = socket(AF_UNIX, SOCK_STREAM, 0);
	if (c < 0) {
		perror("socket");
		exit(1);
	}
	sa.sun_family = AF_UNIX;
	strcpy(sa.sun_path, "/tmp/ncpsock");
	if (connect(c, &sa, sizeof(sa)) < 0) {
		perror("connect");
		exit(1);
	}
	if (argv[1][0] == '-' && argv[1][1] == 'l') {
		/* data-connection waiter: the next incoming data connection
		   becomes this session; its bytes go to stdout */
		write(c, "L\n", 2);
		for (;;) {
			k = read(c, buf, 600);
			if (k <= 0)
				break;
			write(1, buf, k);
		}
		exit(0);
	}
	sprintf(req, "%d %s\n", lsock, host);
	write(c, req, strlen(req));
	pp = getpid();
	if (fork() == 0) {
		if (gtty(0, &sg) == 0) {
			saved_sg = sg;
			sg.sg_flags &= ~ECHO;
			stty(0, &sg);
		}
		signal(SIGINT, sigint);
		for (;;) {
			k = read(0, line, 200);
			if (k == 0) {
				/* ^D at an empty line (stdin EOF): send the V6's
				   end-of-file character down the connection - the
				   V6 login sees EOF, logs out, and its pty is
				   released (the next ./ncpc 1 needs it: there is
				   only one pty, ttyA).  The V6 tty's EOF char is
				   CEOT = 032 (^Z), not ^D: h/tty.h in the NOSC
				   sources, #define CEOT 032 */
				write(c, "\032", 1);
				continue;
			}
			if (k < 0) {
				/* stdin error: close the session (tell the parent) */
				kill(pp, 15);
				exit(0);
			}
			while (k > 0 && line[k-1] == 10)
				k--;
			if (k > 0 && line[k-1] == 13)
				k--;
			line[k] = 015;
			line[k+1] = 10;
			k += 2;
			write(c, line, k);
		}
	}
	for (;;) {
		k = read(c, buf, 600);
		if (k <= 0)
			break;
		write(1, buf, k);
	}
	exit(0);
}
