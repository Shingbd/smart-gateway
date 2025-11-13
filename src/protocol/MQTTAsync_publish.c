/*******************************************************************************
 * Copyright (c) 2012, 2023 IBM Corp., Ian Craggs
 *
 * All rights reserved. This program and the accompanying materials
 * are made available under the terms of the Eclipse Public License v2.0
 * and Eclipse Distribution License v1.0 which accompany this distribution. 
 *
 * The Eclipse Public License is available at 
 *   https://www.eclipse.org/legal/epl-2.0/
 * and the Eclipse Distribution License is available at 
 *   http://www.eclipse.org/org/documents/edl-v10.php.
 *
 * Contributors:
 *    Ian Craggs - initial contribution
 *******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "MQTTAsync.h"

#if !defined(_WIN32)
#include <unistd.h>
#else
#include <windows.h>
#endif

#if defined(_WRS_KERNEL)
#include <OsWrapper.h>
#endif

// 保持原有宏定义和全局变量
#define ADDRESS     "bemfa.com:9501"
#define CLIENTID    "b0e71a2c1fe1438198dda58d71e89611"
#define TOPIC       "tspi0"
// #define payload     "abc"
#define QOS         1
#define TIMEOUT     10000L


int temperature = 0; // 示例温度值
char payload[100];

MQTTAsync client;
MQTTAsync_connectOptions conn_opts = MQTTAsync_connectOptions_initializer;
// 全局变量：标记连接状态
int connected = 0;


int finished = 0;

void connlost(void *context, char *cause)
{
	MQTTAsync client = (MQTTAsync)context;
	MQTTAsync_connectOptions conn_opts = MQTTAsync_connectOptions_initializer;
	int rc;

	printf("\nConnection lost\n");
	if (cause)
		printf("     cause: %s\n", cause);

	printf("Reconnecting\n");
	conn_opts.keepAliveInterval = 20;
	conn_opts.cleansession = 1;
	if ((rc = MQTTAsync_connect(client, &conn_opts)) != MQTTASYNC_SUCCESS)
	{
		printf("Failed to start connect, return code %d\n", rc);
 		finished = 1;
	}
}

void onDisconnectFailure(void* context, MQTTAsync_failureData* response)
{
	printf("Disconnect failed\n");
	finished = 1;
}

void onDisconnect(void* context, MQTTAsync_successData* response)
{
	printf("Successful disconnection\n");
	finished = 1;
}

void onSendFailurep(void* context, MQTTAsync_failureData* response)
{
	MQTTAsync client = (MQTTAsync)context;
	MQTTAsync_disconnectOptions opts = MQTTAsync_disconnectOptions_initializer;
	int rc;

	printf("Message send failed token %d error code %d\n", response->token, response->code);
	opts.onSuccess = onDisconnect;
	opts.onFailure = onDisconnectFailure;
	opts.context = client;
	if ((rc = MQTTAsync_disconnect(client, &opts)) != MQTTASYNC_SUCCESS)
	{
		printf("Failed to start disconnect, return code %d\n", rc);
		exit(EXIT_FAILURE);
	}
}

void onSend(void* context, MQTTAsync_successData* response)
{
    printf("Message delivered (token: %d)\n", response->token);
    // 仅确认发送成功，不调用 disconnect
}


void onConnectFailure(void* context, MQTTAsync_failureData* response)
{
    printf("Message send failed (token: %d, code: %d)\n", response->token, response->code);
    // 发送失败时可尝试重发，而非直接断开
}


void onConnect(void* context, MQTTAsync_successData* response)
{
    printf("Successful connection\n");
    connected = 1;  // 标记连接成功
}

int messageArrived(void* context, char* topicName, int topicLen, MQTTAsync_message* m)
{
	/* not expecting any messages */
	return 1;
}


void mqtt_disconnect(void)
{
    if (client == NULL || !connected)
        return;

    MQTTAsync_disconnectOptions opts = MQTTAsync_disconnectOptions_initializer;
    opts.onSuccess = onDisconnect;
    opts.onFailure = onDisconnectFailure;
    MQTTAsync_disconnect(client, &opts);

    // 等待断开完成
    while (!finished)
    {
        #if defined(_WIN32)
            Sleep(100);
        #else
            usleep(100000);
        #endif
    }

    MQTTAsync_destroy(&client);
    client = NULL;
    connected = 0;
    printf("MQTT disconnected\n");
}




int mqtt_init(void)
{
 int rc;
    connected = 0;   // 重置连接状态
    finished = 0;    // 重置结束标记

    if ((rc = MQTTAsync_create(&client, ADDRESS, CLIENTID, MQTTCLIENT_PERSISTENCE_NONE, NULL)) != MQTTASYNC_SUCCESS)
    {
        printf("Failed to create client, return code %d\n", rc);
        return rc;
    }

    if ((rc = MQTTAsync_setCallbacks(client, client, connlost, messageArrived, NULL)) != MQTTASYNC_SUCCESS)
    {
        printf("Failed to set callbacks, return code %d\n", rc);
        MQTTAsync_destroy(&client);
        return rc;
    }

    conn_opts.keepAliveInterval = 20;
    conn_opts.cleansession = 1;
    conn_opts.onSuccess = onConnect;       // 连接成功回调（仅标记状态）
    conn_opts.onFailure = onConnectFailure;
    conn_opts.context = client;

    if ((rc = MQTTAsync_connect(client, &conn_opts)) != MQTTASYNC_SUCCESS)
    {
        printf("Failed to connect, return code %d\n", rc);
        MQTTAsync_destroy(&client);
        return rc;
    }

    // 等待连接成功（超时处理）
    int timeout = 0;
    while (!connected && !finished && timeout < 100)  // 最多等10秒（100*100ms）
    {
        #if defined(_WIN32)
            Sleep(100);
        #else
            usleep(100000);  // 100ms
        #endif
        timeout++;
    }

    if (!connected)
    {
        printf("Connect timeout\n");
        MQTTAsync_destroy(&client);
        return -1;
    }

    printf("MQTT initialized and connected\n");
    return 0;  // 连接成功
}
  

int mqtt_publish(int prompt,const char *topic)
{
  // 检查连接状态
    if (!connected)
    {
        printf("MQTT not connected, cannot publish\n");
        return -1;
    }

    // 生成 payload
    if (prompt == 0)
    {
        temperature += 1;
		if(temperature > 30) temperature = -20; // 示例温度循环
        snprintf(payload, sizeof(payload), "Temperature: %d°C", temperature);
    }
    else if (prompt == 1)
    {
        // 湿度逻辑
        snprintf(payload, sizeof(payload), "Humidity: ...");
    }
    else if (prompt == 2)
    {
        // 报警逻辑
        snprintf(payload, sizeof(payload), "Alarm: ...");
    }
    else
    {
        printf("Invalid prompt\n");
        return -2;
    }

    // 发送消息
    MQTTAsync_responseOptions opts = MQTTAsync_responseOptions_initializer;
    MQTTAsync_message pubmsg = MQTTAsync_message_initializer;
    int rc;

    opts.onSuccess = onSend;       // 发送成功回调（仅确认，不断开）
    opts.onFailure = onSendFailurep;
    opts.context = client;

    pubmsg.payload = payload;
    pubmsg.payloadlen = strlen(payload);
    pubmsg.qos = QOS;
    pubmsg.retained = 0;

    if ((rc = MQTTAsync_sendMessage(client, topic, &pubmsg, &opts)) != MQTTASYNC_SUCCESS)
    {
        printf("Failed to send message, return code %d\n", rc);
        return rc;
    }

    printf("Message sent: %s\n", payload);
    return 0;
}

