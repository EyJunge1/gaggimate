#pragma once
#define xTaskCreate(...)
#define xTaskDelayUntil(...)
#define vTaskDelay(...) fakeDelay()
static TickType_t xTaskGetTickCount() { return 0; }
