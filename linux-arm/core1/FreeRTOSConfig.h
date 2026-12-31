// コア 1 で動かす FreeRTOS の設定。コア 0 の Linux とは、別々に動く
#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H
#include <stdint.h>
void c1_panic(const char *fmt, ...);
uint64_t c1_run_us(void);

#define configNUMBER_OF_CORES                   1               // FreeRTOS から見えるのは、コア 1 だけ
#define configCPU_CLOCK_HZ                      150000000
#define configTICK_RATE_HZ                      1000            // 1 刻み = 1 ミリ秒
#define configTICK_TYPE_WIDTH_IN_BITS           TICK_TYPE_WIDTH_32_BITS
#define configUSE_PREEMPTION                    1
#define configMAX_PRIORITIES                    8
#define configMINIMAL_STACK_SIZE                256             // 語 (4 バイト) の数
#define configMAX_TASK_NAME_LEN                 12
#define configTOTAL_HEAP_SIZE                   (64 * 1024)     // タスクのスタックや queue は、ここから取る
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configSUPPORT_STATIC_ALLOCATION         0
#define configUSE_MUTEXES                       1
#define configUSE_TASK_NOTIFICATIONS            1
#define configUSE_TIMERS                        0
#define configUSE_IDLE_HOOK                     1               // 仕事がないときは眠る
#define configUSE_TICK_HOOK                     0

// Cortex-M33。RP2350 は、ふつうの (secure の) 状態だけで使う
#define configENABLE_TRUSTZONE                  0
#define configRUN_FREERTOS_SECURE_ONLY          1
#define configENABLE_MPU                        0
#define configENABLE_FPU                        1
#define configKERNEL_INTERRUPT_PRIORITY         0xf0            // いちばん弱い
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    0x40            // FreeRTOS の関数を呼ぶ割り込みは、0x40 以上の数にする

// 間違いを見つけたら、Linux に知らせて止まる
#define configASSERT(x)                         do { if (!(x)) c1_panic("FreeRTOS の使い方が正しくありません: " #x); } while (0)
#define configCHECK_FOR_STACK_OVERFLOW          2
#define configUSE_MALLOC_FAILED_HOOK            1

// tasks の命令で使う、タスクごとの時間の割合
#define configUSE_TRACE_FACILITY                1
#define configGENERATE_RUN_TIME_STATS           1
#define configRUN_TIME_COUNTER_TYPE             uint64_t
#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS()
#define portGET_RUN_TIME_COUNTER_VALUE()        c1_run_us()

#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskDelayUntil                 1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_uxTaskGetStackHighWaterMark     1
#define INCLUDE_xTaskGetSchedulerState          1
#endif
