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
