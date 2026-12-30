/* ncpd - user-space NCP daemon for 2.11BSD, v0.1
 *
 * AF_UNIX front end on /tmp/ncpsock; AF_IMPLINK raw socket on the wire.
 * Client protocol: connect, send one request line "<lskt> <host>\n"
 * (e.g. "3 10.0.0.40"), then raw bytes flow both ways (the client is
 * responsible for line endings, like ntel).
 * v0.1: one session at a time; the session ends when the client closes.
 * The NCP handshake is ntel's empirical one; the code is ntel's handle().
 */
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <netinet/in.h>
#include <netimp/if_imp.h>
#include <stdio.h>

u_long inet_addr();
int s;
int curc = -1;
int curlink = 2;	/* data link of this session (from the peer's rts) */
int strpending = 0;	/* their send-socket str seen; answer with rts once link known */
char cls[9];		/* CLS to send when the session ends */
int havecls = 0;
int verbose = 0;	/* -v turns on the op dump */
char buf[600];
char cbuf[600];
struct sockaddr_in to, from; int fromlen;
char out2[8]; char out5[16]; char out6[16];
int hhsz[14] = { 1, 10, 10, 9, 8, 4, 8, 2, 2, 2, 2, 12, 1, 1 };

#define V if (verbose) printf

sendhh(cmd, n)
char *cmd;
int n;
{
	char out[600];
	int i;
	for (i = 0; i < 600; i++)
		out[i] = 0;
	((struct imp_leader *)out)->il_format = IMP_NFF;
	((struct imp_leader *)out)->il_mtype = IMPTYPE_DATA;
	((struct imp_leader *)out)->il_link = 0;
	out[12] = 0;
	out[13] = 8;
	out[14] = (n >> 8) & 0377;
	out[15] = n & 0377;
	out[16] = 0;
	for (i = 0; i < n; i++)
		out[17 + i] = cmd[i];
	i = 17 + n;
	if (i & 1)
		i++;
	return sendto(s, out, i, 0, &from, sizeof(from));
}

senddata(t, n)
char *t;
int n;
{
	char out[600];
	int i;
	for (i = 0; i < 600; i++)
		out[i] = 0;
	((struct imp_leader *)out)->il_format = IMP_NFF;
	((struct imp_leader *)out)->il_mtype = IMPTYPE_DATA;
	((struct imp_leader *)out)->il_link = curlink;
	out[12] = 0;
	out[13] = 8;
	out[14] = (n >> 8) & 0377;
	out[15] = n & 0377;
	out[16] = 0;
	for (i = 0; i < n; i++)
		out[17 + i] = t[i];
	i = 17 + n;
	if (i & 1)
		i++;
	return sendto(s, out, i, 0, &from, sizeof(from));
}

handle(b, n)
char *b;
int n;
{
	struct imp_leader *ip;
	int p, cnt, op, q;  char out3[16]; char out4[16];

	ip = (struct imp_leader *)b;
	if (ip->il_mtype != 0)
		return;
	if (ip->il_link != 0) {
		cnt = ((b[14]&0377) << 8) | (b[15]&0377);
		V("ncpd: data link=%d n=%d\n", ip->il_link, cnt);
		if (curc >= 0)
			write(curc, b+17, cnt);
		out4[0] = 4;
		out4[1] = ip->il_link;
		out4[2] = 0;
		out4[3] = 012;
		out4[4] = 0;
		out4[5] = 0;
		out4[6] = 2;
		out4[7] = 0;
		sendhh(out4, 8);
		return;
	}
	if (n < 18)
		return;
	cnt = ((b[14] & 0377) << 8) | (b[15] & 0377);
	p = 17;
	while (p < 17 + cnt) {
		op = b[p] & 0377;
		if (op > 13)
			return;
		V("ncpd: op=%d\n", op);
		if (verbose) {
			for (q = 0; q < hhsz[op]; q++)
				printf(" %o", b[p+q]&0377);
			printf("\n");
		}
		if (op == 9) {
			out2[0] = 10;
			out2[1] = b[p + 1];
			sendhh(out2, 2);
		}
		if (op == 12) {
			out2[0] = 13;
			sendhh(out2, 1);
		}
		if (op == 2 && (b[p+7] | b[p+8]) != 0) {
			/* their send-socket str: the link number comes in their rts
			   (same message stream, next command) - defer the answer */
			out6[0] = 1;
			out6[1] = b[p+5];
			out6[2] = b[p+6];
			out6[3] = b[p+7];
			out6[4] = b[p+8];
			out6[5] = b[p+1];
			out6[6] = b[p+2];
			out6[7] = b[p+3];
			out6[8] = b[p+4];
			strpending = 1;
			V("ncpd: str pending\n");
		}
		if (op == 2 && (b[p+7] | b[p+8]) == 0) {
			out4[0] = 4;
			out4[1] = 2;
			out4[2] = 0;
			out4[3] = 1;
			out4[4] = 0;
			out4[5] = 0;
			out4[6] = 0;
			out4[7] = 040;
			sendhh(out4, 8);
			V("ncpd: str->all\n");
		}
		if (op == 1 && (b[p+8] == 1 || b[p+8] == 3) && b[p+9] >= 2 && b[p+9] <= 71) {
			curlink = b[p+9];
			if (strpending) {
				out6[9] = b[p+9];
				sendhh(out6, 10);
				strpending = 0;
				V("ncpd: str->rts link=%d\n", b[p+9]);
			}
			out3[0] = 2;
			out3[1] = b[p+5];
			out3[2] = b[p+6];
			out3[3] = b[p+7];
			out3[4] = b[p+8];
			out3[5] = b[p+1];
			out3[6] = b[p+2];
			out3[7] = b[p+3];
			out3[8] = b[p+4];
			out3[9] = 040;
			sendhh(out3, 10);
			V("ncpd: rts->str\n");
			cls[0] = 3;
			cls[1] = b[p+5]; cls[2] = b[p+6]; cls[3] = b[p+7]; cls[4] = b[p+8];
			cls[5] = b[p+1]; cls[6] = b[p+2]; cls[7] = b[p+3]; cls[8] = b[p+4];
			havecls = 1;
			out4[0] = 4;
			out4[1] = b[p+9];
			out4[2] = 0;
			out4[3] = 1;
			out4[4] = 0;
			out4[5] = 0;
			out4[6] = 0;
			out4[7] = 040;
			sendhh(out4, 8);
			V("ncpd: all-1-32\n");
		}
		p += hhsz[op];
	}
}

session(c)
int c;
{
	char line[120];
	char *host;
	int k, n, i, lsock, maxfd;
	fd_set rfds;

	curc = c;
	strpending = 0;
	havecls = 0;
	curlink = 2;
	k = read(c, line, 110);
	if (k <= 0)
		return;
	line[k] = 0;
	lsock = atoi(line);
	i = 0;
	while (line[i] && line[i] != ' ')
		i++;
	if (line[i] != ' ')
		return;
	host = &line[i+1];
	k = 0;
	while (host[k]) {
		if (host[k] < ' ' || host[k] == '\n') {
			host[k] = 0;
			break;
		}
		k++;
	}
	V("ncpd: session lskt=%d host=%s\n", lsock, host);
	to.sin_family = AF_IMPLINK;
	to.sin_addr.s_addr = inet_addr(host);
	from.sin_family = to.sin_family;
	from.sin_addr.s_addr = to.sin_addr.s_addr;
	for (i = 0; i < 16; i++)
		out5[i] = 0;
	out5[0] = 1;
	out5[8] = lsock & 0377;
	out5[9] = 2;
	sendhh(out5, 10);
	for (;;) {
		FD_ZERO(&rfds);
		FD_SET(s, &rfds);
		FD_SET(c, &rfds);
		maxfd = s > c ? s : c;
		if (select(maxfd + 1, &rfds, 0, 0, 0) < 0) {
			perror("select");
			return;
		}
		if (FD_ISSET(c, &rfds)) {
			k = read(c, cbuf, 600);
			if (k <= 0) {
				if (havecls) {
					sendhh(cls, 9);
					V("ncpd: session end -> cls\n");
				}
				return;
			}
			senddata(cbuf, k);
		}
		if (FD_ISSET(s, &rfds)) {
			fromlen = sizeof(from);
			n = recvfrom(s, buf, 600, 0, &from, &fromlen);
			if (n > 0)
				handle(buf, n);
		}
	}
}

main(argc, argv)
int argc;
char **argv;
{
	struct sockaddr_un sa;
	int u, c, len;

	if (argc > 1 && argv[1][0] == '-' && argv[1][1] == 'v')
		verbose = 1;
	s = socket(AF_IMPLINK, SOCK_RAW, 0);
	if (s < 0) {
		perror("implink socket");
		exit(1);
	}
	u = socket(AF_UNIX, SOCK_STREAM, 0);
	if (u < 0) {
		perror("unix socket");
		exit(1);
	}
	sa.sun_family = AF_UNIX;
	strcpy(sa.sun_path, "/tmp/ncpsock");
	unlink(sa.sun_path);
	if (bind(u, &sa, sizeof(sa)) < 0) {
		perror("bind");
		exit(1);
	}
	if (listen(u, 5) < 0) {
		perror("listen");
		exit(1);
	}
	V("ncpd: listening on /tmp/ncpsock\n");
	for (;;) {
		len = sizeof(sa);
		c = accept(u, &sa, &len);
		if (c < 0) {
			perror("accept");
			continue;
		}
		session(c);
		close(c);
		curc = -1;
	}
}
