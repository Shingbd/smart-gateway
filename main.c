#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <unistd.h>
#include "mqtt.h"


int main(int argc, char const *argv[])
{
    start_mqtt_thread();
    printf("mqtt start >>>>\n");
    mqtt_init();
    while(1){
        mqtt_publish(0 ,"FjIhYCJz6004");
        sleep(1);
    }

    return 0;
}
