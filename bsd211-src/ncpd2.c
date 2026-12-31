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
#define S_INB 4			/* inbound accept in progress (fd = -1) */
#define S_WAIT 5		/* client waiting for an incoming data conn */
#define S_LISTEN 6		/* client serving inbound connections to lskt */
#define S_DATINIT 7		/* our data-init str sent; waiting for the peer */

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
	int inb;		/* 1 = inbound (server side; no unix client) */
	int inbphase;		/* 1 A sent, 2 socket number sent */
	char inbX[4];		/* the initiator's socket bytes */
};
struct sess sess[NSESS];
int dancer = -1;		/* session whose RFC dance is in progress */
int dance_age = 0;		/* seconds the dance has been waiting */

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
	int p, cnt, op, q, i, d, wasd;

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
				if (sess[i].fd >= 0)
					write(sess[i].fd, b+17, cnt);
				else if (sess[i].inb == 1) {
					V("ncpd: inb echo n=%d\n", cnt);
					senddata(b+17, cnt, ip->il_link);
				} else {
					V("ncpd: data conn n=%d\n", cnt);
					for (q = 0; q < cnt && q < 60; q++)
						printf(" %o", b[17+q]&0377);
					if (cnt)
						printf("\n");
				}
				break;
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
		wasd = 0;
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
			wasd = 1;	/* consumed: not an inbound rfc */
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
		/* ---- inbound (server) side: the V6's user telnet dials our
		   socket 1.  One sess[] entry per inbound connection (state
		   S_INB, fd=-1: no unix client; its data is echoed back).
		   phase 1: RFC accepted, A sent -> its ALL -> our socket number
		   phase 2: socket number sent -> its str (save out6), its rts
		            -> hhrts + hhstr + ALL -> state S_ACT, data flows */
		if (op == 1 && dancer < 0 && !wasd &&
		    (b[p+8] == 1 || b[p+8] == 3) && b[p+9] >= 2 &&
		    b[p+9] <= 71) {
			/* a listener client ("S 1") gets the connection;
			   without one it is an fd-less echo session */
			for (i = 0; i < NSESS; i++)
				if (sess[i].state == S_LISTEN &&
				    sess[i].lsock == (b[p+8] & 0377))
					break;
			if (i == NSESS) {
				for (i = 0; i < NSESS; i++)
					if (sess[i].state == S_FREE)
						break;
				if (i < NSESS)
					sess[i].fd = -1;
			}
			if (i < NSESS) {
				sess[i].state = S_INB;
				sess[i].inb = 1;
				sess[i].inbphase = 1;
				sess[i].link = b[p+9];
				sess[i].strpending = 0;
				sess[i].havecls = 0;
				for (q = 0; q < 4; q++)
					sess[i].inbX[q] = b[p + 1 + q];
				V("ncpd: inbound rfc -> session %d link=%d\n", i,
				    sess[i].link);
				/* A: hhstr - the sockets swapped: the incoming
				   RFC's socket fields reversed (hr_cpsk on their
				   side reads bytes 5..8 as its local socket) */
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
				V("ncpd: inb A sent\n");
			}
		}
		if (op == 4 && dancer < 0) {
			for (i = 0; i < NSESS; i++)
				if (sess[i].state == S_INB && sess[i].inbphase == 1) {
					/* their ALL answer to A: the file is in
					   "socket number wait" (fs_uisnw) - send our
					   socket number as 4-byte data on the link
					   (fi_ssn: [0][0][lo][hi]) */
					out3[0] = 0; out3[1] = 0;
					out3[2] = 4; out3[3] = 020;
					senddata(out3, 4, sess[i].link);
					sess[i].inbphase = 2;
					V("ncpd: inb socket number sent (session %d)\n", i);
					break;
				}
		}
		if (op == 2 && dancer < 0 && (b[p+7] | b[p+8]) != 0) {
			for (i = 0; i < NSESS; i++)
				if (sess[i].state == S_INB && sess[i].inbphase == 2) {
					/* their data-connection str: the link comes
					   in the rts next - defer the answer */
					sess[i].out6[0] = 1;
					sess[i].out6[1] = b[p+5];
					sess[i].out6[2] = b[p+6];
					sess[i].out6[3] = b[p+7];
					sess[i].out6[4] = b[p+8];
					sess[i].out6[5] = b[p+1];
					sess[i].out6[6] = b[p+2];
					sess[i].out6[7] = b[p+3];
					sess[i].out6[8] = b[p+4];
					sess[i].strpending = 1;
					V("ncpd: inb str pending (session %d)\n", i);
					break;
				}
			if (i == NSESS) {
				/* an hhstr answering our data-init rts (stor):
				   the session keeps the link we put in the rts;
				   answer hhrts (swapped) + ALL. */
				for (i = 0; i < NSESS; i++)
					if (sess[i].state == S_DATINIT)
						break;
				if (i < NSESS) {
					sess[i].state = S_ACT;
					sess[i].inb = 2;
					sess[i].strpending = 0;
					sess[i].havecls = 1;
					for (q = 0; q < 8; q++)
						sess[i].rtsf[q] = b[p + 1 + q];
					sess[i].cls[0] = 3;
					for (q = 0; q < 4; q++) {
						sess[i].cls[1 + q] = b[p + 5 + q];
						sess[i].cls[5 + q] = b[p + 1 + q];
					}
					out3[0] = 1;
					out3[1] = b[p+5];
					out3[2] = b[p+6];
					out3[3] = b[p+7];
					out3[4] = b[p+8];
					out3[5] = b[p+1];
					out3[6] = b[p+2];
					out3[7] = b[p+3];
					out3[8] = b[p+4];
					out3[9] = sess[i].link;
					sendhh(out3, 10);
					out4[0] = 4;
					out4[1] = sess[i].link;
					out4[2] = 0;
					out4[3] = 1;
					out4[4] = 0;
					out4[5] = 0;
					out4[6] = 0;
					out4[7] = 040;
					sendhh(out4, 8);
					V("ncpd: data-init rts answered: hhrts+all link=%d (session %d)\n",
					    sess[i].link, i);
					i = 0;	/* skip the bare-str handler below */
				}
				if (i == NSESS) {
				/* a bare str: the V6's RELATIVE|DIRECT open (srvrftp's
				   data connection). A waiting client (ncpc -l) gets
				   this connection; otherwise an fd-less session.
				   Answer hhrts (a link of ours) + hhstr + ALL, the
				   socket fields swapped. */
				for (i = 0; i < NSESS; i++)
					if (sess[i].state == S_WAIT)
						break;
				if (i == NSESS)
					for (i = 0; i < NSESS; i++)
						if (sess[i].state == S_FREE)
							break;
				if (i < NSESS) {
					if (sess[i].state == S_FREE)
						sess[i].fd = -1;
					sess[i].state = S_ACT;
					sess[i].inb = 2;	/* data conn: no echo */
					sess[i].link = picklink();
					sess[i].strpending = 0;
					sess[i].havecls = 1;
					for (q = 0; q < 8; q++)
						sess[i].rtsf[q] = b[p + 1 + q];
					/* CLS to send when our client closes the
					   waiter (STOR end-of-file): same swap as
					   the hhrts answer above */
					sess[i].cls[0] = 3;
					for (q = 0; q < 4; q++) {
						sess[i].cls[1 + q] = b[p + 5 + q];
						sess[i].cls[5 + q] = b[p + 1 + q];
					}
					out3[0] = 1;
					out3[1] = b[p+5];
					out3[2] = b[p+6];
					out3[3] = b[p+7];
					out3[4] = b[p+8];
					out3[5] = b[p+1];
					out3[6] = b[p+2];
					out3[7] = b[p+3];
					out3[8] = b[p+4];
					out3[9] = sess[i].link;
					sendhh(out3, 10);
					out3[0] = 2;
					out3[9] = 040;
					sendhh(out3, 10);
					out4[0] = 4;
					out4[1] = sess[i].link;
					out4[2] = 0;
					out4[3] = 1;
					out4[4] = 0;
					out4[5] = 0;
					out4[6] = 0;
					out4[7] = 040;
					sendhh(out4, 8);
					V("ncpd: bare str -> data conn link=%d (session %d)\n",
					    sess[i].link, i);
				}
				}
			}
		}
		if (op == 1 && dancer < 0 && b[p+9] >= 2 && b[p+9] <= 71) {
			for (i = 0; i < NSESS; i++)
				if (sess[i].state == S_INB && sess[i].inbphase == 2 &&
				    sess[i].strpending) {
					/* their rts: hhrts (filling in the link),
					   hhstr and ALL - the data connection opens */
					sess[i].out6[9] = b[p+9];
					sendhh(sess[i].out6, 10);
					sess[i].strpending = 0;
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
					for (q = 0; q < 8; q++)
						sess[i].rtsf[q] = b[p + 1 + q];
					sess[i].cls[0] = 3;
					for (q = 0; q < 4; q++) {
						sess[i].cls[1 + q] = b[p + 5 + q];
						sess[i].cls[5 + q] = b[p + 1 + q];
					}
					sess[i].havecls = 1;
					sess[i].link = b[p+9];
					sess[i].state = S_ACT;
					V("ncpd: inb data conn open link=%d (session %d)\n",
					    b[p+9], i);
					/* wake the listener client (teld/ftpd): a
					   NUL byte means "connection is active" */
					if (sess[i].fd >= 0) {
						out2[0] = 0;
						write(sess[i].fd, out2, 1);
					}
					break;
				}
		}
		if (op == 1 && dancer < 0 && b[p+8] != 1 &&
		    b[p+9] >= 2 && b[p+9] <= 71) {
			/* the V6's data-connection rts (STOR: its receive
			   socket is announced with an rts, not a str).  Take
			   a waiter like the bare-str case and answer hhstr
			   + ALL with the fields swapped; the link is the rts'
			   link (the rts sender picks it).  An hhrts here
			   would be a polarity error (hhe_bpar). */
			for (i = 0; i < NSESS; i++)
				if (sess[i].state == S_DATINIT)
					break;
			if (i < NSESS) {
				/* the peer's answer to our data-init str: its
				   hhrts decides the link.  Answer hhstr (fields
				   swapped) + ALL; the session becomes the data
				   connection. */
				sess[i].state = S_ACT;
				sess[i].inb = 2;
				sess[i].link = b[p+9];
				sess[i].strpending = 0;
				sess[i].havecls = 1;
				for (q = 0; q < 8; q++)
					sess[i].rtsf[q] = b[p + 1 + q];
				sess[i].cls[0] = 3;
				for (q = 0; q < 4; q++) {
					sess[i].cls[1 + q] = b[p + 5 + q];
					sess[i].cls[5 + q] = b[p + 1 + q];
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
				out4[0] = 4;
				out4[1] = b[p+9];
				out4[2] = 0;
				out4[3] = 1;
				out4[4] = 0;
				out4[5] = 0;
				out4[6] = 0;
				out4[7] = 040;
				sendhh(out4, 8);
				V("ncpd: data-init answered: hhstr+all link=%d (session %d)\n",
				    b[p+9], i);
				i = NSESS;	/* done: skip the wait-handler below */
			} else {
			for (i = 0; i < NSESS; i++)
				if (sess[i].state == S_WAIT)
					break;
			}
			if (i < NSESS) {
				sess[i].state = S_ACT;
				sess[i].inb = 2;	/* data conn: no echo */
				sess[i].link = b[p+9];
				sess[i].strpending = 0;
				sess[i].havecls = 1;
				for (q = 0; q < 8; q++)
					sess[i].rtsf[q] = b[p + 1 + q];
				sess[i].cls[0] = 3;
				for (q = 0; q < 4; q++) {
					sess[i].cls[1 + q] = b[p + 5 + q];
					sess[i].cls[5 + q] = b[p + 1 + q];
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
				V("ncpd: rts data conn link=%d (session %d)\n",
				    sess[i].link, i);
			}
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
	if (sendhh(out4, 10) < 0) {
		/* interface down (ENETDOWN/EHOSTUNREACH): don't hold the
		   single dancer slot for 45 s - free the session at once */
		V("ncpd: dance aborted (send failed)\n");
		close(sess[i].fd);
		sess[i].state = S_FREE;
		sess[i].fd = -1;
		dancer = -1;
		dance_age = 0;
	}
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
			if ((sess[i].state == S_NEW || sess[i].state == S_ACT ||
			     sess[i].state == S_WAIT ||
			     sess[i].state == S_LISTEN) && sess[i].fd >= 0) {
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
					sess[i].inb = 0;
					sess[i].strpending = 0;
					sess[i].havecls = 0;
					sess[i].link = 0;
				}
			}
		}
		for (i = 0; n > 0 && i < NSESS; i++) {
			if (sess[i].state == S_NEW && FD_ISSET(sess[i].fd, &rfds)) {
				int n2;

				/* one byte at a time up to the newline: a client
				   may already have written session data after the
				   request line (teld's pty prompt) - a bulk read
				   would swallow it */
				k = 0;
				for (;;) {
					n2 = read(sess[i].fd, &line[k], 1);
					if (n2 <= 0)
						break;
					if (line[k] == '\n')
						break;
					if (k < 100)
						k++;
				}
				if (n2 <= 0) {
					close(sess[i].fd);
					sess[i].state = S_FREE;
					sess[i].fd = -1;
					continue;
				}
				line[k] = 0;
				if (line[0] == 'L') {
					/* data-connection waiter: the next incoming
					   bare-str connection becomes this session */
					sess[i].state = S_WAIT;
					V("ncpd: session %d: data waiter\n", i);
					continue;
				}
				if (line[0] == 'S') {
					/* server listener: inbound connections to
					   this lskt come to this client */
					sess[i].lsock = atoi(line + 1);
					sess[i].state = S_LISTEN;
					V("ncpd: session %d: listener lskt=%d\n", i,
					    sess[i].lsock);
					continue;
				}
				if (line[0] == 'D') {
					/* data connection initiator for the
					   inbound control session: "D <toff> <moff>"
					   (their offset, our offset).  Send an hhstr
					   from our socket [0,0,4,020+off] to
					   the peer's relative socket (their
					   ctl RFC socket + off). */
					int ci, toff, moff;
					char *q;

					q = line + 1;
					while (*q == ' ')
						q++;
					toff = atoi(q);
					while (*q && *q != ' ')
						q++;
					moff = atoi(q + 1);
					for (ci = 0; ci < NSESS; ci++)
						if (sess[ci].state == S_ACT &&
						    sess[ci].inb == 1)
							break;
					if (ci < NSESS) {
						out3[1] = 0;
						out3[2] = 0;
						out3[3] = 4;
						out3[4] = 020 + moff;
						out3[5] = sess[ci].inbX[0];
						out3[6] = sess[ci].inbX[1];
						out3[7] = sess[ci].inbX[2];
						out3[8] = (sess[ci].inbX[3] + toff) & 0377;
						if (moff & 1) {
							/* send socket: str */
							out3[0] = 2;
							out3[9] = 010;
						} else {
							/* receive socket: rts with a link */
							out3[0] = 1;
							out3[9] = picklink();
							sess[i].link = out3[9];
						}
						V("ncpd: data-init op=%d ours=%o %o %o %o theirs=%o %o %o %o lnk=%o\n",
						    out3[0] & 0377,
						    out3[1] & 0377, out3[2] & 0377, out3[3] & 0377, out3[4] & 0377,
						    out3[5] & 0377, out3[6] & 0377, out3[7] & 0377, out3[8] & 0377,
						    out3[9] & 0377);
						sendhh(out3, 10);
						sess[i].state = S_DATINIT;
					} else
						V("ncpd: D: no inbound control session\n");
					continue;
				}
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
			if ((sess[i].state == S_WAIT ||
			     sess[i].state == S_LISTEN) &&
			    FD_ISSET(sess[i].fd, &rfds)) {
				k = read(sess[i].fd, cbuf, 600);
				if (k <= 0) {
					close(sess[i].fd);
					sess[i].state = S_FREE;
					sess[i].fd = -1;
					continue;
				}
			}
			if (sess[i].state == S_ACT && sess[i].fd >= 0 &&
			    FD_ISSET(sess[i].fd, &rfds)) {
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
				V("ncpd: sess %d up n=%d link=%d\n", i, k,
				    sess[i].link);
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
