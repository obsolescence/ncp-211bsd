#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netimp/if_imp.h>
#include <stdio.h>
u_long inet_addr();
char b[600];
main() {
 int s, i;
 struct sockaddr_in to;
 struct imp_leader *ip;
 s = socket(AF_IMPLINK, SOCK_RAW, 0);
 if (s < 0) { perror("socket"); exit(1); }
 for (i = 0; i < 600; i++) b[i] = 0;
 ip = (struct imp_leader *)b;
 ip->il_format = IMP_NFF;
 ip->il_mtype = IMPTYPE_DATA;
 ip->il_link = 2;
 b[12] = 0; b[13] = 0; b[14] = 0; b[15] = 4;
 to.sin_family = AF_IMPLINK;
 to.sin_addr.s_addr = inet_addr("10.0.0.41");
 i = sendto(s, b, 44, 0, &to, sizeof(to));
 printf("sendto=%d\n", i);
 exit(0);
}
