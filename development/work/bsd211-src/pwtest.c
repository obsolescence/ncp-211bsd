#include <stdio.h>
#include <pwd.h>
char *crypt();

main()
{
	struct passwd *p;
	char salt[3];

	p = getpwnam("root");
	if (!p) {
		printf("no root\n");
		exit(1);
	}
	printf("name=%s pass=[%s] uid=%d\n", p->pw_name, p->pw_passwd,
	    p->pw_uid);
	salt[0] = p->pw_passwd[0];
	salt[1] = p->pw_passwd[1];
	salt[2] = 0;
	printf("salt=[%s] crypt99=[%s]\n", salt, crypt("Secret99", salt));
	printf("crypt99x=[%s]\n", crypt("Secret99x", salt));
}
