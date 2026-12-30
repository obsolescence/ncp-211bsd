#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <stdio.h>

main()
{
	int s, c, n, len;
	struct sockaddr_un sa;
	char buf[64];

	s = socket(AF_UNIX, SOCK_STREAM, 0);
	printf("s=%d\n", s);
	if (s < 0)
		exit(1);
	sa.sun_family = AF_UNIX;
	strcpy(sa.sun_path, "/tmp/usock");
	unlink("/tmp/usock");
	if (bind(s, &sa, sizeof(sa)) < 0) {
		perror("bind");
		exit(1);
	}
	if (listen(s, 5) < 0) {
		perror("listen");
		exit(1);
	}
	if (fork() == 0) {
		sleep(1);
		c = socket(AF_UNIX, SOCK_STREAM, 0);
		if (connect(c, &sa, sizeof(sa)) < 0) {
			perror("connect");
			exit(1);
		}
		write(c, "hello", 5);
		n = read(c, buf, 63);
		buf[n] = 0;
		printf("child got %d [%s]\n", n, buf);
		exit(0);
	}
	len = sizeof(sa);
	c = accept(s, &sa, &len);
	printf("accept c=%d\n", c);
	if (c < 0) {
		perror("accept");
		exit(1);
	}
	n = read(c, buf, 63);
	buf[n] = 0;
	printf("srv read %d [%s]\n", n, buf);
	write(c, "world", 5);
	wait();
	exit(0);
}
