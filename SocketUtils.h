#pragma once
#include <unistd.h>
#include <fcntl.h>

void setNonBlockAndCloseOnExec(int sockfd);