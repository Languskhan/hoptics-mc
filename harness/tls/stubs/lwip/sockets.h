#pragma once
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <unistd.h>
#define lwip_send(f, b, n, x) send(f, b, n, (x) | MSG_NOSIGNAL)
#define lwip_recv recv
#define lwip_fcntl fcntl
#define lwip_ioctl ioctl
#define lwip_getpeername getpeername
