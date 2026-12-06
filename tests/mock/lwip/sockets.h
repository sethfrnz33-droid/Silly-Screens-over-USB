#pragma once
#include <errno.h>
#define MSG_DONTWAIT 0x40
int send(int fd,const void*p,size_t n,int flags);

int recv(int fd,void*p,size_t n,int flags);
