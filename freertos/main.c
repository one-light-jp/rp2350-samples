// Pico 2 で FreeRTOS を動かす: 3 つの計算を、2 つのコアに割り振る
//
// WORK_A、WORK_B、WORK_C は、休まず計算を続ける、同じ優先度のタスク。
// どのコアで動かすかを、FreeRTOS に任せた場合と、固定した場合で比べる。
// LED を点滅させるタスクは優先度が高いので、計算で忙しくても遅れない。
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/bootrom.h"
#include "FreeRTOS.h"
#include "task.h"

#define WORKS   3
#define CORE0   (1u << 0)
#define CORE1   (1u << 1)
#define LED     PICO_DEFAULT_LED_PIN

static TaskHandle_t work[WORKS];
static const char *const name[WORKS] = { "WORK_A", "WORK_B", "WORK_C" };
static volatile uint32_t count[WORKS][2], moves[WORKS];     // コアごとの計算の回数と、コアが変わった回数

// 動きの記録。タスクごとに分けてあるので、2 つのコアが同時に書いても混ざらない
typedef struct { uint8_t core; uint32_t start, end; } rec_t;
static rec_t rec[WORKS][100];
static volatile uint32_t nrec[WORKS];
static volatile bool recording;

// 計算を 1 回する（約 50 マイクロ秒）。中身に意味はない
static uint32_t __time_critical_func(calc)(uint32_t x) {
    for (int i = 0; i < 1000; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; }
    return x;
}

static void work_task(void *arg) {
    int me = (int)arg;
    uint32_t x = me + 1, last = 0, prev = time_us_32();
    bool was = false;
    for (;;) {
        x = calc(x);
        uint32_t core = get_core_num(), now = time_us_32();
        count[me][core]++;
        if (core != last) moves[me]++;
        bool on = recording;
        uint32_t n = nrec[me];
        if (on) {       // 前の計算から間が空いたか、コアが変わったら、新しい区間にする
            if (!was || core != last || now - prev > 200) {
                if (n < count_of(rec[0])) { rec[me][n] = (rec_t){ core, now, now }; nrec[me] = n + 1; }
            } else if (n) rec[me][n - 1].end = now;
        }
        was = on;
        last = core;
        prev = now;
        if (!x) panic("計算が 0 になった");     // 起きない。計算を省かれないように、答えを使う
    }
}

static void led_task(void *arg) {
    gpio_init(LED);
    gpio_set_dir(LED, GPIO_OUT);
    for (TickType_t t = xTaskGetTickCount();; xTaskDelayUntil(&t, pdMS_TO_TICKS(250))) gpio_xor_mask(1u << LED);
}

// 動けるコアを選び直し、1 秒間の計算の回数を数える
static void measure(const char *title, uint32_t a, uint32_t b, uint32_t c) {
    vTaskCoreAffinitySet(work[0], a);       // ★ CORE0、CORE1、CORE0 | CORE1（どちらでもよい）
    vTaskCoreAffinitySet(work[1], b);
    vTaskCoreAffinitySet(work[2], c);
    vTaskDelay(pdMS_TO_TICKS(100));
    uint32_t c0[WORKS][2], m0[WORKS], all = 0;
    for (int i = 0; i < WORKS; i++) { c0[i][0] = count[i][0]; c0[i][1] = count[i][1]; m0[i] = moves[i]; }
    vTaskDelay(pdMS_TO_TICKS(1000));
    for (int i = 0; i < WORKS; i++) { c0[i][0] = count[i][0] - c0[i][0]; c0[i][1] = count[i][1] - c0[i][1]; m0[i] = moves[i] - m0[i]; }
    printf("%s\n", title);
    for (int i = 0; i < WORKS; i++) {
        printf("  %s  コア 0: %5lu 回  コア 1: %5lu 回  引っ越し %3lu 回\n", name[i], c0[i][0], c0[i][1], m0[i]);
        all += c0[i][0] + c0[i][1];
    }
    printf("  合計 %lu 回（1 秒間）\n", all);
}

// 20 ミリ秒間の動きを記録して、書き出す（時刻は、記録を始めてからのマイクロ秒）
static void record(void) {
    for (int i = 0; i < WORKS; i++) nrec[i] = 0;
    uint32_t t0 = time_us_32();
    recording = true;
    vTaskDelay(pdMS_TO_TICKS(20));
    recording = false;
    vTaskDelay(pdMS_TO_TICKS(10));
    for (int i = 0; i < WORKS; i++)
        for (uint32_t k = 0; k < nrec[i]; k++)
            printf("コア %u  %s  %5lu - %5lu\n", rec[i][k].core, name[i], rec[i][k].start - t0, rec[i][k].end - t0);
}

static void cmd_task(void *arg) {
    while (!stdio_usb_connected()) vTaskDelay(pdMS_TO_TICKS(100));
    printf("\nFreeRTOS %s、コアは %d つ\n", tskKERNEL_VERSION_NUMBER, configNUMBER_OF_CORES);
    printf("f: 任せる  p: 固定する  o: 1 コアだけ  t: 記録を取る  b: 書き込みモード\n");
    for (;;) {
        switch (getchar_timeout_us(0)) {
        case 'f': measure("任せる", CORE0 | CORE1, CORE0 | CORE1, CORE0 | CORE1); break;
        case 'p': measure("固定する: A はコア 0、B と C はコア 1", CORE0, CORE1, CORE1); break;
        case 'o': measure("1 コアだけ: 3 つともコア 0", CORE0, CORE0, CORE0); break;
        case 't': record(); break;
        case 'b': printf("書き込みモードにします\n"); vTaskDelay(pdMS_TO_TICKS(100)); rom_reset_usb_boot(0, 0);
        default: vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
}

// FreeRTOS が間違いを見つけたときに呼ぶ関数
void vApplicationStackOverflowHook(TaskHandle_t t, char *n) { panic("スタックがあふれた: %s", n); }
void vApplicationMallocFailedHook(void) { panic("メモリーが足りない"); }

int main(void) {
    stdio_init_all();
    for (int i = 0; i < WORKS; i++) xTaskCreate(work_task, name[i], 512, (void *)i, 1, &work[i]);
    xTaskCreate(led_task, "LED", 512, NULL, 3, NULL);       // 数が大きいほど、優先される
    xTaskCreate(cmd_task, "CMD", 1024, NULL, 2, NULL);
    vTaskStartScheduler();                                  // ここから、2 つのコアでタスクが動く
}
