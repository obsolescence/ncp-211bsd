#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netimp/if_imp.h>
#include <stdio.h>
u_long inet_addr();
char b[600];
main()
{
 int s, i, j;
 struct sockaddr_in to;
 struct imp_leader *ip;
 s = socket(AF_IMPLINK, SOCK_RAW, 0);
 if (s < 0) { perror("socket"); exit(1); }
 for (i = 0; i < 600; i++) b[i] = 0;
 ip = (struct imp_leader *)b;
 ip->il_format = IMP_NFF;
 ip->il_mtype = IMPTYPE_DATA;
 ip->il_link = 0;
 b[12] = 0;
 b[13] = 8;
 b[14] = 0;
 b[15] = 8;
 b[16] = 0;
 b[17] = 4;
 b[18] = 2;
 b[19] = 0;
 b[20] = 1;
 b[21] = 0;
 b[22] = 1;
 b[23] = 0;
 b[24] = 1;
 to.sin_family = AF_IMPLINK;
 to.sin_addr.s_addr = inet_addr("10.0.0.40");
 i = sendto(s, b, 26, 0, &to, sizeof(to));
 printf("sendto=%d\n", i);
 alarm(15);
 i = recv(s, b, 600, 0);
 printf("recv=%d\n", i);
 for (j = 0; j < 40 && j < i; j++) printf("%o ", b[j] & 0377);
 printf("\n");
 exit(0);
}
