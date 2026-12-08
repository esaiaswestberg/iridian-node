// What lwIP needs to know about the computer the tests run on.
#ifndef CC_H
#define CC_H

#include <stdio.h>
#include <stdlib.h>

#define LWIP_RAND() ((u32_t)rand())
#define LWIP_PLATFORM_ASSERT(text) do { printf("lwIP: %s\n", text); abort(); } while (0)

#endif
