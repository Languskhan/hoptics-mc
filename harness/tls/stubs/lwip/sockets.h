#pragma once
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#define lwip_send(f, b, n, x) send(f, b, n, (x) | MSG_NOSIGNAL)
#define lwip_recv recv
#define lwip_fcntl fcntl
