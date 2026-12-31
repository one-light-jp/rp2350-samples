// 使える機能は、Linux 用の標準の構成とほぼ同じ
#define MICROPY_CONFIG_ROM_LEVEL (MICROPY_CONFIG_ROM_LEVEL_EXTRA_FEATURES)
#include "variants/mpconfigvariant_common.h"

// 例外の処理には、C ライブラリの setjmp を使う。1.22.2 の機械語の方は、GCC 14 の最適化で
// 「戻り先を 1 つ戻す」行が消えてしまい、2 回目の例外で止まる
#define MICROPY_NLR_SETJMP (1)

// printf の仲間は、C ライブラリの物を使う。socket が使う C ライブラリの関数も同じ物を使うので、
// MicroPython が持っている方を入れると、名前がぶつかる
#define MICROPY_USE_INTERNAL_PRINTF (0)
