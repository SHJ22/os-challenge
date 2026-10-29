#include "server.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char *argv[])
{
    //return server_run(5003);
    if(argc != 2){
        fprintf(stderr, "usage: %s port\n", argv[0]);
        return 1;
    }
    char *end =NULL;
    long port =strtol(argv[1], &end, 10);
    if(end==argv[1] || *end !='\0' || port <=0 || port>65535){
        fprintf(stderr, "invalid port:%s\n",argv[1];
        return 1;
    }
    return server_run((uint16_t)port);
}
