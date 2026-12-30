#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netimp/if_imp.h>
#include <stdio.h>
u_long inet_addr();
char b[600];
main()
{
 int s, i;
 struct sockaddr_in to;
 struct imp_leader *ip;
 s = socket(AF_IMPLINK, SOCK_RAW, 0);
 if (s < 0) { perror("socket"); exit(1); }
 for (i = 0; i < 600; i++) b[i] = 0;
 ip = (struct imp_leader *)b;
 ip->il_format = IMP_NFF;
 ip->il_mtype = IMPTYPE_DATA;
 ip->il_link = 77;
 strcpy(b + sizeof(struct imp_leader), "Hello211");
 to.sin_family = AF_IMPLINK;
 to.sin_addr.s_addr = inet_addr("10.0.0.40");
 i = sendto(s, b, sizeof(struct imp_leader) + 9, 0, &to, sizeof(to));
 printf("sendto=%d\n", i);
 if (i < 0) { perror("sendto"); exit(1); }
 i = recv(s, b, sizeof(b), 0);
 printf("recv=%d\n", i);
 if (i < 0) { perror("recv"); exit(1); }
 ip = (struct imp_leader *)b;
 printf("mtype=%d link=%d len=%d\n", ip->il_mtype, ip->il_link, i);
 exit(0);
}
