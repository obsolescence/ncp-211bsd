/* ncpd - user-space NCP daemon for 2.11BSD, v0.2 (multi-session)
 *
 * AF_UNIX front end on /tmp/ncpsock; AF_IMPLINK raw socket on the wire.
 * Client: connect, send one request line "<lskt> <host>\n" (e.g.
 * "3 10.0.0.40"), then raw bytes flow both ways.
 * Up to NSESS simultaneous sessions.  The RFC dance is serialised (one
 * session at a time: the peer's answers during the dance are about "the"
 * connection being set up); after the rts gives the data link the session is
 * active and its data is demultiplexed by il_link.
 * -v turns on the op dump.
 */
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netimp/if_imp.h>
#include <stdio.h>

u_long inet_addr();
int s;				/* AF_IMPLINK raw socket */
int verbose = 0;
char buf[600];
char cbuf[600];
struct sockaddr_in to, from; int fromlen;
int hhsz[14] = { 1, 10, 10, 9, 8, 4, 8, 2, 2, 2, 2, 12, 1, 1 };

#define NSESS 8
#define S_FREE 0
#define S_NEW 1			/* accepted; request line not read yet */
#define S_PEND 2		/* request parsed; waiting for the dance */
#define S_ACT 3			/* link assigned; data flows */

struct sess {
	int fd;
	int state;
	int lsock;
	char host[20];
	char cls[9];		/* CLS we send at close (swapped, from the rts) */
	char rtsf[8];		/* raw rts socket bytes, to match the peer's CLS */
	int havecls;
	int strpending;
	char out6[10];		/* pending answer to the peer's send-socket str */
	int link;
	int proplink;		/* link proposed in the RFC (and the zero-str ALL) */
};
struct sess sess[NSESS];
int dancer = -1;		/* session whose RFC dance is in progress */
int dance_age = 0;		/* seconds the dance has been waiting */
int inb_state = 0;		/* inbound (server) connection: 0 idle, 1 A sent, 2 B sent, 3 C sent, 4 open */
int inb_strpending = 0;
char inb_out6[10];
int inb_dlink = 0;		/* the V6's data-connection link (from its rts) */
char inbX[4];			/* the initiator's socket bytes */
int inb_link;

char out2[8]; char out3[16]; char out4[16];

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
	return sendto(s, out, i, 0, &to, sizeof(to));
}

senddata(t, n, link)
char *t;
int n;
int link;
{
	char out[600];
	int i;
	for (i = 0; i < 600; i++)
		out[i] = 0;
	((struct imp_leader *)out)->il_format = IMP_NFF;
	((struct imp_leader *)out)->il_mtype = IMPTYPE_DATA;
	((struct imp_leader *)out)->il_link = link;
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
	return sendto(s, out, i, 0, &to, sizeof(to));
}

wire(b, n)
char *b;
int n;
{
	struct imp_leader *ip;
	int p, cnt, op, q, i, d;

	ip = (struct imp_leader *)b;
	if (ip->il_mtype != 0)
		return;
	if (ip->il_link != 0) {
		cnt = ((b[14]&0377) << 8) | (b[15]&0377);
		V("ncpd: data link=%d n=%d\n", ip->il_link, cnt);
		if (verbose && cnt > 0 && cnt < 40) {
			for (q = 0; q < cnt; q++)
				printf(" %o", b[17+q]&0377);
			printf("\n");
		}
		for (i = 0; i < NSESS; i++)
			if (sess[i].state == S_ACT && sess[i].link == ip->il_link) {
				write(sess[i].fd, b+17, cnt);
				break;
			}
		if (i == NSESS && inb_state == 4 && ip->il_link == inb_dlink) {
			V("ncpd: inb echo n=%d\n", cnt);
			senddata(b+17, cnt, inb_dlink);
		}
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
			   (next command in the stream) - defer the answer */
			if (dancer >= 0) {
				d = dancer;
				sess[d].out6[0] = 1;
				sess[d].out6[1] = b[p+5];
				sess[d].out6[2] = b[p+6];
				sess[d].out6[3] = b[p+7];
				sess[d].out6[4] = b[p+8];
				sess[d].out6[5] = b[p+1];
				sess[d].out6[6] = b[p+2];
				sess[d].out6[7] = b[p+3];
				sess[d].out6[8] = b[p+4];
				sess[d].strpending = 1;
				V("ncpd: str pending\n");
			}
		}
		if (op == 2 && (b[p+7] | b[p+8]) == 0) {
			/* the zero-fskt str (the listener's): answer with an ALL carrying
			   the link proposed for this dance (was hardcoded 2: collided
			   with a running session's link and drew hhe_snc) */
			out4[0] = 4;
			out4[1] = (dancer >= 0) ? sess[dancer].proplink : 2;
			out4[2] = 0;
			out4[3] = 1;
			out4[4] = 0;
			out4[5] = 0;
			out4[6] = 0;
			out4[7] = 040;
			sendhh(out4, 8);
			V("ncpd: str-zero -> all link=%d\n", out4[1]);
		}
		if (op == 1 && dancer >= 0 && (b[p+8] == 1 || b[p+8] == 3) &&
		    b[p+9] >= 2 && b[p+9] <= 71) {
			d = dancer;
			if (sess[d].strpending) {
				sess[d].out6[9] = b[p+9];
				sendhh(sess[d].out6, 10);
				sess[d].strpending = 0;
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
			sess[d].cls[0] = 3;
			sess[d].cls[1] = b[p+5]; sess[d].cls[2] = b[p+6];
			sess[d].cls[3] = b[p+7]; sess[d].cls[4] = b[p+8];
			sess[d].cls[5] = b[p+1]; sess[d].cls[6] = b[p+2];
			sess[d].cls[7] = b[p+3]; sess[d].cls[8] = b[p+4];
			sess[d].havecls = 1;
			for (q = 0; q < 8; q++)
				sess[d].rtsf[q] = b[p + 1 + q];
			sess[d].link = b[p+9];
			sess[d].state = S_ACT;
			dancer = -1;
			dance_age = 0;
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
		if (op == 3) {
			/* CLS from the peer: find the session by its socket bytes */
			for (i = 0; i < NSESS; i++) {
				if (sess[i].state != S_ACT)
					continue;
				for (q = 0; q < 8; q++)
					if (sess[i].rtsf[q] != b[p + 1 + q])
						break;
				if (q == 8) {
					V("ncpd: peer cls -> session %d closed\n", i);
					close(sess[i].fd);
					sess[i].state = S_FREE;
					sess[i].fd = -1;
					break;
				}
			}
		}
		if (op == 11) {
			V("ncpd: peer err %o %o %o\n", b[p+1]&0377, b[p+2]&0377, b[p+3]&0377);
		}
		/* inbound data connection (V6 initiates after the ICP socket-number):
		   its str -> remember; its rts -> answer (hhrts + hhstr + ALL) */
		if (op == 2 && dancer < 0 && inb_state == 2 && (b[p+7] | b[p+8]) != 0) {
			inb_out6[0] = 1;
			inb_out6[1] = b[p+5];
			inb_out6[2] = b[p+6];
			inb_out6[3] = b[p+7];
			inb_out6[4] = b[p+8];
			inb_out6[5] = b[p+1];
			inb_out6[6] = b[p+2];
			inb_out6[7] = b[p+3];
			inb_out6[8] = b[p+4];
			inb_strpending = 1;
			V("ncpd: inb str pending\n");
		}
		if (op == 1 && dancer < 0 && inb_state == 2 && inb_strpending &&
		    b[p+9] >= 2 && b[p+9] <= 71) {
			inb_out6[9] = b[p+9];
			sendhh(inb_out6, 10);
			inb_strpending = 0;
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
			out4[0] = 4;
			out4[1] = b[p+9];
			out4[2] = 0;
			out4[3] = 1;
			out4[4] = 0;
			out4[5] = 0;
			out4[6] = 0;
			out4[7] = 040;
			sendhh(out4, 8);
			inb_dlink = b[p+9];
			inb_state = 4;
			V("ncpd: inb data conn open link=%d\n", inb_dlink);
		}
		/* ---- inbound (server) side: accept RFC to our socket 1 ---- */
		if (op == 1 && dancer < 0 && inb_state == 0 && b[p+8] == 1 &&
		    b[p+9] >= 2 && b[p+9] <= 71) {
			inb_link = b[p+9];
			for (q = 0; q < 4; q++)
				inbX[q] = b[p + 1 + q];
			V("ncpd: inbound rfc link=%d\n", inb_link);
			/* A: hhstr - the sockets swapped: the incoming RFC's
			   socket fields reversed (hr_cpsk on their side reads
			   bytes 5..8 as its local socket = the last bytes of the
			   RFC's sender socket) */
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
			inb_state = 1;
			V("ncpd: inb A sent\n");
		}
		if (op == 4 && inb_state == 1) {
			/* their ALL answer to A: the file is now in "socket number
			   wait" (fs_uisnw) - send our socket number as 4-byte data
			   on the link (fi_ssn: [0][0][lo][hi]) */
			out3[0] = 0; out3[1] = 0; out3[2] = 4; out3[3] = 020;
			senddata(out3, 4, inb_link);
			inb_state = 2;
			V("ncpd: inb socket number sent\n");
		}
		if (op == 1 && dancer < 0 && inb_state == 2 && b[p+9] == inb_link) {
			/* their rts: send C (our receive-socket rts with the link) */
			out3[0] = 1; out3[1] = 0; out3[2] = 0; out3[3] = 0; out3[4] = 020;
			out3[5] = inbX[0]; out3[6] = inbX[1]; out3[7] = inbX[2]; out3[8] = inbX[3];
			out3[9] = inb_link;
			sendhh(out3, 10);
			inb_state = 3;
			V("ncpd: inb C sent\n");
		}
		if (op == 2 && dancer < 0 && inb_state == 3) {
			/* their hhstr: open; send our ALL */
			inb_state = 4;
			V("ncpd: inb open\n");
			out4[0] = 4; out4[1] = inb_link; out4[2] = 0; out4[3] = 1;
			out4[4] = 0; out4[5] = 0; out4[6] = 0; out4[7] = 040;
			sendhh(out4, 8);
		}
		p += hhsz[op];
	}
}

picklink()
{
	int l, i, used;

	for (l = 2; l < 72; l++) {
		used = 0;
		for (i = 0; i < NSESS; i++)
			if (sess[i].state == S_ACT && sess[i].link == l)
				used = 1;
		if (!used)
			return l;
	}
	return 2;
}

start_dance(i)
int i;
{
	dancer = i;
	dance_age = 0;
	sess[i].proplink = picklink();
	to.sin_family = AF_IMPLINK;
	to.sin_addr.s_addr = inet_addr(sess[i].host);
	V("ncpd: session %d: rfc lskt=%d host=%s\n", i, sess[i].lsock, sess[i].host);
	out4[0] = 1;
	out4[1] = 0;
	out4[2] = 0;
	out4[3] = 0;
	out4[4] = 0;
	out4[5] = 0;
	out4[6] = 0;
	out4[7] = 0;
	out4[8] = sess[i].lsock & 0377;
	out4[9] = sess[i].proplink;
	sendhh(out4, 10);
}

main(argc, argv)
int argc;
char **argv;
{
	struct sockaddr_un sa;
	int u, c, len, i, n, k, maxfd;
	char line[120];
	char *hp;
	fd_set rfds;
	struct timeval tv;

	if (argc > 1 && argv[1][0] == '-' && argv[1][1] == 'v')
		verbose = 1;
	for (i = 0; i < NSESS; i++) {
		sess[i].state = S_FREE;
		sess[i].fd = -1;
	}
	s = socket(AF_IMPLINK, SOCK_RAW, 0);
	if (s < 0) {
		perror("implink socket");
		exit(1);
	}
	to.sin_family = AF_IMPLINK;
	to.sin_addr.s_addr = inet_addr("10.0.0.40");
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
		FD_ZERO(&rfds);
		FD_SET(s, &rfds);
		FD_SET(u, &rfds);
		maxfd = s > u ? s : u;
		for (i = 0; i < NSESS; i++) {
			if (sess[i].state == S_NEW || sess[i].state == S_ACT) {
				FD_SET(sess[i].fd, &rfds);
				if (sess[i].fd > maxfd)
					maxfd = sess[i].fd;
			}
		}
		tv.tv_sec = 5;
		tv.tv_usec = 0;
		n = select(maxfd + 1, &rfds, 0, 0, &tv);
		if (n < 0) {
			perror("select");
			exit(1);
		}
		if (n == 0) {
			/* timeout tick: if the dance hangs (peer never answers),
			   give the session up instead of locking the daemon */
			if (dancer >= 0) {
				dance_age += 5;
				if (dance_age > 45) {
					V("ncpd: dance timeout, session %d freed\n", dancer);
					close(sess[dancer].fd);
					sess[dancer].state = S_FREE;
					sess[dancer].fd = -1;
					dancer = -1;
					dance_age = 0;
				}
			}
		}
		if (n > 0 && FD_ISSET(s, &rfds)) {
			fromlen = sizeof(from);
			k = recvfrom(s, buf, 600, 0, &from, &fromlen);
			if (k > 0)
				wire(buf, k);
		}
		if (n > 0 && FD_ISSET(u, &rfds)) {
			len = sizeof(sa);
			c = accept(u, &sa, &len);
			if (c >= 0) {
				for (i = 0; i < NSESS; i++)
					if (sess[i].state == S_FREE)
						break;
				if (i == NSESS) {
					close(c);
				} else {
					sess[i].fd = c;
					sess[i].state = S_NEW;
					sess[i].strpending = 0;
					sess[i].havecls = 0;
					sess[i].link = 0;
				}
			}
		}
		for (i = 0; n > 0 && i < NSESS; i++) {
			if (sess[i].state == S_NEW && FD_ISSET(sess[i].fd, &rfds)) {
				k = read(sess[i].fd, line, 110);
				if (k <= 0) {
					close(sess[i].fd);
					sess[i].state = S_FREE;
					sess[i].fd = -1;
					continue;
				}
				line[k] = 0;
				sess[i].lsock = atoi(line);
				hp = line;
				while (*hp && *hp != ' ')
					hp++;
				if (*hp != ' ') {
					close(sess[i].fd);
					sess[i].state = S_FREE;
					sess[i].fd = -1;
					continue;
				}
				hp++;
				k = 0;
				while (hp[k] && hp[k] != '\n' && k < 19) {
					sess[i].host[k] = hp[k];
					k++;
				}
				sess[i].host[k] = 0;
				sess[i].state = S_PEND;
				V("ncpd: session %d: lskt=%d host=%s\n", i, sess[i].lsock, sess[i].host);
			}
			if (sess[i].state == S_ACT && FD_ISSET(sess[i].fd, &rfds)) {
				k = read(sess[i].fd, cbuf, 600);
				if (k <= 0) {
					if (sess[i].havecls) {
						sendhh(sess[i].cls, 9);
						V("ncpd: session %d end -> cls\n", i);
					}
					close(sess[i].fd);
					sess[i].state = S_FREE;
					sess[i].fd = -1;
					continue;
				}
				senddata(cbuf, k, sess[i].link);
			}
		}
		if (dancer < 0) {
			for (i = 0; i < NSESS; i++)
				if (sess[i].state == S_PEND) {
					start_dance(i);
					break;
				}
		}
	}
}
