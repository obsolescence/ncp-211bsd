/* ntel - NCP telnet client for 2.11BSD (user-space, AF_IMPLINK raw socket)
 * usage: ntel [-v] [host]     (default host 10.0.0.40)
 * The NCP handshake is the same empirical one that ncpd uses:
 *   RFC from socket 0001 / link 2 -> str -> rts -> str -> ALL
 * Every data message is answered with an ALL (1 msg, 32 bits) so the
 * peer's netwrite() never sleeps in anyalloc().
 */
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netimp/if_imp.h>
#include <stdio.h>
#include <sgtty.h>
#include <signal.h>

u_long inet_addr();
int s;
int verbose = 0;
struct sgttyb saved_sg;

sigint() {
        stty(0, &saved_sg);
        exit(0);
}
char buf[600];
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
        ((struct imp_leader *)out)->il_link = 2;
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
                V("ntel: data link=%d n=%d\n", ip->il_link, cnt);
                write(1, b+17, cnt);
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
                V("ntel: op=%d\n", op);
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
                        out6[0] = 1;
                        out6[1] = b[p+5];
                        out6[2] = b[p+6];
                        out6[3] = b[p+7];
                        out6[4] = b[p+8];
                        out6[5] = b[p+1];
                        out6[6] = b[p+2];
                        out6[7] = b[p+3];
                        out6[8] = b[p+4];
                        out6[9] = 2;
                        sendhh(out6, 10);
                        V("ntel: str->rts\n");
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
                        V("ntel: str->all\n");
                }
                if (op == 1 && (b[p+8] == 1 || b[p+8] == 3) && b[p+9] >= 2 && b[p+9] <= 71) {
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
                        V("ntel: rts->str\n");
                        out4[0] = 4;
                        out4[1] = b[p+9];
                        out4[2] = 0;
                        out4[3] = 1;
                        out4[4] = 0;
                        out4[5] = 0;
                        out4[6] = 0;
                        out4[7] = 040;
                        sendhh(out4, 8);
                        V("ntel: all-1-32\n");
                }
                p += hhsz[op];
        }
}

main(argc, argv)
int argc;
char **argv;
{
        int n, i;
        int lsock = 1;
        char *host = "10.0.0.40";

        for (i = 1; i < argc; i++) {
                if (argv[i][0] == '-' && argv[i][1] == 'v')
                        verbose = 1;
                else if (argv[i][0] == '-' && argv[i][1] == 's' && i + 1 < argc) {
                        lsock = atoi(argv[++i]);
                } else
                        host = argv[i];
        }
        s = socket(AF_IMPLINK, SOCK_RAW, 0);
        if (s < 0) {
                perror("socket");
                exit(1);
        }
        to.sin_family = AF_IMPLINK;
        to.sin_addr.s_addr = inet_addr(host);
        from.sin_family = to.sin_family;
        from.sin_addr.s_addr = to.sin_addr.s_addr;
        out5[0] = 1;
        out5[1] = 0;
        out5[2] = 0;
        out5[3] = 0;
        out5[4] = 0;
        out5[5] = 0;
        out5[6] = 0;
        out5[7] = 0;
        out5[8] = lsock & 0377;
        out5[9] = 2;
        V("ntel: rfc to %s\n", host);
        sendhh(out5, 10);
        if (fork() == 0) {
                char line[200];
                int k;
                struct sgttyb sg;
                if (gtty(0, &sg) == 0) {
                        saved_sg = sg;
                        sg.sg_flags &= ~ECHO;
                        stty(0, &sg);
                }
                signal(SIGINT, sigint);
                for (;;) {
                        k = read(0, line, 200);
                        if (k < 1)
                                exit(0);
                        while (k > 0 && line[k-1] == 10)
                                k--;
                        if (k > 0 && line[k-1] == 13)
                                k--;
                        line[k] = 015;
                        line[k+1] = 10;         /* decimal 10 = '\n' (12 was form feed!) */
                        k += 2;
                        senddata(line, k);
                }
        }
        for (;;) {
                n = (fromlen = sizeof(from), recvfrom(s, buf, 600, 0, &from, &fromlen));
                if (n <= 0) {
                        perror("recv");
                        break;
                }
                handle(buf, n);
        }
}
