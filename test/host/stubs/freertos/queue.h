#pragma once
#include "FreeRTOS.h"
typedef struct mock_queue *QueueHandle_t;
QueueHandle_t xQueueCreate(size_t count,size_t item_size);
int xQueueReceive(QueueHandle_t q,void *out,TickType_t ticks);
int xQueueSend(QueueHandle_t q,const void *item,TickType_t ticks);
unsigned uxQueueMessagesWaiting(QueueHandle_t q);
