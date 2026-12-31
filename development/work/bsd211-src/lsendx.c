#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netimp/if_imp.h>
#include <stdio.h>
u_long inet_addr();
char b[600];
main(argc, argv) int argc; char **argv; {
 int s, i, n, len;
 char *t;
 struct sockaddr_in to;
 struct imp_leader *ip;
 if (argc < 2) exit(1);
 t = argv[1];
 n = strlen(t);
 s = socket(AF_IMPLINK, SOCK_RAW, 0);
 if (s < 0) { perror("socket"); exit(1); }
 for (i = 0; i < 600; i++) b[i] = 0;
 ip = (struct imp_leader *)b;
 ip->il_format = IMP_NFF;
 ip->il_mtype = IMPTYPE_DATA;
 ip->il_link = 2;
 b[13] = 8;
 b[15] = n + 2;
 for (i = 0; i < n; i++) b[17+i] = t[i];
 b[17+n] = 015;
 b[18+n] = 12;
 len = 12 + 5 + n + 2;
 if (len & 1) len++;
 to.sin_family = AF_IMPLINK;
 to.sin_addr.s_addr = inet_addr("10.0.0.40");
 i = sendto(s, b, len, 0, &to, sizeof(to));
 printf("sendto=%d\n", i);
 exit(0);
}
