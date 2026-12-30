#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netimp/if_imp.h>
#include <stdio.h>
char b[600];
main()
{
 int s, i, j, k;
 s = socket(AF_IMPLINK, SOCK_RAW, 0);
 if (s < 0) { perror("socket"); exit(1); }
 alarm(20);
 for (k = 0; k < 4; k++) {
  i = recv(s, b, 600, 0);
  if (i < 0) { perror("recv"); exit(0); }
  printf("recv %d: ", i);
  for (j = 0; j < 28 && j < i; j++) printf("%o ", b[j] & 0377);
  printf("\n");
 }
 exit(0);
}
