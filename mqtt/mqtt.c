#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "MQTTAsync.h"
#include "mqtt.h"

void *MQTT_subsrcibe_thread(void *arg)
{
    MQTT_asubscribe();
    printf("MQTT subscribe thread exiting.\n");

    return (void *)0;
}