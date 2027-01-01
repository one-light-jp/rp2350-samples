// FreeRTOS の設定。2 つのコアを、1 つの FreeRTOS で使う
#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

// 2 コアで使うための設定
#define configNUMBER_OF_CORES                   2       // ★ コアの数
#define configUSE_CORE_AFFINITY                 1       // ★ タスクごとに、動けるコアを選べるようにする
#define configRUN_MULTIPLE_PRIORITIES           1       // 優先度の違うタスクを、2 つのコアで同時に動かしてよい
#define configUSE_PASSIVE_IDLE_HOOK             0
#define configTICK_CORE                         0       // 時間を数えるのは、コア 0
#define configSUPPORT_PICO_SYNC_INTEROP         1       // Pico SDK の鍵を、FreeRTOS のタスクからも安全に使う
#define configSUPPORT_PICO_TIME_INTEROP         1

#define configTICK_RATE_HZ                      1000    // 1 刻み = 1 ミリ秒
#define configTICK_TYPE_WIDTH_IN_BITS           TICK_TYPE_WIDTH_32_BITS
#define configUSE_PREEMPTION                    1
#define configUSE_TIME_SLICING                  1       // 同じ優先度のタスクは、1 刻みごとに交代する
#define configMAX_PRIORITIES                    8
#define configMINIMAL_STACK_SIZE                256     // 語（4 バイト）の数
#define configMAX_TASK_NAME_LEN                 12
#define configTOTAL_HEAP_SIZE                   (64 * 1024)     // タスクのスタックは、ここから取る
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configSUPPORT_STATIC_ALLOCATION         0
#define configUSE_MUTEXES                       1
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
// 下の 4 つは、Pico SDK との橋渡しが使う
#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               (configMAX_PRIORITIES - 1)
#define configTIMER_QUEUE_LENGTH                8
#define configTIMER_TASK_STACK_DEPTH            512

// Cortex-M33
#define configENABLE_TRUSTZONE                  0
#define configRUN_FREERTOS_SECURE_ONLY          1
#define configENABLE_MPU                        0
#define configENABLE_FPU                        1
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    16

// 間違いを見つけたら止まる
#include <assert.h>
#define configASSERT(x)                         assert(x)
#define configCHECK_FOR_STACK_OVERFLOW          2
#define configUSE_MALLOC_FAILED_HOOK            1

#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskDelayUntil                 1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1
#define INCLUDE_xTimerPendFunctionCall          1
#endif
