#include <sys/types.h>
#include <stdio.h>
u_long inet_addr();
u_long ntohl();
u_long htonl();
u_long a, n, h;
main()
{
 a = inet_addr("10.0.0.41");
 printf("a=%o %o\n", ((u_short *)&a)[0], ((u_short *)&a)[1]);
 n = ntohl(a);
 printf("n=%o %o\n", ((u_short *)&n)[0], ((u_short *)&n)[1]);
 h = htonl(n);
 printf("h=%o %o\n", ((u_short *)&h)[0], ((u_short *)&h)[1]);
 h = htonl(0x0A000029L);
 printf("h2=%o %o\n", ((u_short *)&h)[0], ((u_short *)&h)[1]);
 n = ntohl(0x0A000029L);
 printf("n2=%o %o\n", ((u_short *)&n)[0], ((u_short *)&n)[1]);
 exit(0);
}
