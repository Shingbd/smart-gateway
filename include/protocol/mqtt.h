#ifndef MQTT_H
#define MQTT_H

#ifdef __cplusplus
extern "C" {
#endif

int start_mqtt_thread();
int stop_mqtt_thread();
int mqtt_publish(int prompt, const char *topic);
int mqtt_init(void);

#ifdef __cplusplus
}
#endif

#endif /* MQTT_H */