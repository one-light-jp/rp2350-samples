// Pico 2 の LED を点滅させながら、シェルの命令で速さを変える
#include <stdlib.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/shell/shell.h>

// led0 は、ボードの設定ファイル (デバイスツリー) に書いてある名前。Pico 2 では GP25
static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static atomic_t period = ATOMIC_INIT(500);      // 点滅の間隔 (ミリ秒)

// uart:~$ blink 100
static int cmd_blink(const struct shell *sh, size_t argc, char **argv)
{
	int ms = atoi(argv[1]);

	if (ms < 10 || ms > 10000) {
		shell_error(sh, "10 から 10000 で指定してください");
		return -EINVAL;
	}
	atomic_set(&period, ms);
	shell_print(sh, "%d ミリ秒ごとに切り替えます", ms);
	return 0;
}
SHELL_CMD_ARG_REGISTER(blink, NULL, "点滅の間隔を変える (ミリ秒)", cmd_blink, 2, 0);

// uart:~$ bootsel
// BOOTSEL のボタンを押さなくても、次のプログラムを書き込めるようにする。チップの中の起動プログラムを呼ぶ
static int cmd_bootsel(const struct shell *sh, size_t argc, char **argv)
{
	const volatile uint16_t *volatile table = (void *)0x16;     // 起動プログラムの、関数を探す関数の番地
	void *(*lookup)(uint32_t, uint32_t) = (void *)(uintptr_t)*table;
	int (*rom_reboot)(uint32_t, uint32_t, uint32_t, uint32_t) = lookup('R' | 'B' << 8, 4);

	shell_print(sh, "書き込みモードにします");
	rom_reboot(2, 200, 0, 0);               // 2 = 書き込みモード。0.2 秒後
	return 0;
}
SHELL_CMD_REGISTER(bootsel, NULL, "書き込みモードで起動し直す", cmd_bootsel);

int main(void)
{
	if (!gpio_is_ready_dt(&led) || gpio_pin_configure_dt(&led, GPIO_OUTPUT_ACTIVE) < 0) {
		return 0;
	}
	while (true) {
		gpio_pin_toggle_dt(&led);
		k_msleep(atomic_get(&period));  // 待っている間は、シェルのスレッドが動く
	}
}
