# PIO で LAN につなぐ

> [!WARNING]
> **実機では未確認です。** ビルドと、PC 上での確認までです。

[ホームページ版](https://www.one-light.jp/product/rp2350b/pio/ether/)では、図を動かして試せます。

<img src="img/1_top.webp" alt="RP2350Bボードから 7 本の線が PHY の基板につながり、その LAN の端子からケーブルで PC につながっている絵。PC のブラウザーのボタンで、ボードの LED がつく" width="420">

RP2350 に、イーサネットの回路はありません。PIO と、PHY（ファイ）という 1 個 200 円ほどの IC を組み合わせて、100 Mbps の LAN につなぎます。

できあがるのは、小さな Web サーバーです。PC やスマートフォンのブラウザーから、ボードの LED をつけられます。

絵はイメージです。電源と GND、PHY の設定用の 2 本、ボタンの線は省いています。

## 1 秒に 5000 万回、2 ビットずつ

PHY とマイコンの間は、RMII という決まりで話します。50 MHz の時計に合わせて、2 本の線に 1 ビットずつ、合わせて 2 ビットを出します。5000 万 × 2 で、毎秒 1 億ビットです。

<img src="img/2_bits.webp" alt="時計と 2 本のデータの線の波形" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/ether/#bits)

## 送る瞬間は、試して決める

PHY は、時計が 0 から 1 に上がる瞬間に、線を読みます。その 7 ナノ秒前から 2 ナノ秒後までは、線を動かしてはいけません。ところが、時計と返事が IC や基板の中を通る時間は、組み立ててみないとわかりません。

そこで、動かす瞬間を約 3.3 ナノ秒ずつずらした 6 通りを用意し、起動したときに全部試します。PHY には、送った物をそのまま返す機能があります。200 通ずつ送り、正しく戻った数で選びます。

<img src="img/3_phase.webp" alt="6 通りの、線が動く時間" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/ether/#phase)

赤い帯は、動かしてはいけない時間です。動く時間に幅があるのは、150 MHz の PIO が、時計に気づくまでに最大 6.7 ナノ秒ばらつくからです。時計が 1 の時間と 0 の時間は、同じとして描いています。

## ブラウザーから、LED まで

LED がつくまでに通る所を、順番に並べました。ページでは、ボタンを押すと順にたどります。実際には一瞬です。

<img src="img/4_trip.webp" alt="ブラウザーの「つける」ボタンから、PHY、PIO と DMA、lwIP、main.c を通って、LED がつくまでの 5 つの段階" width="760">

▶ [ページで動かす](https://www.one-light.jp/product/rp2350b/pio/ether/#trip)

## 5 つのステートマシンで、分担する

どれも、2〜16 命令の短いプログラムです。PIO は 3 ブロックのうち 2 つを使います。

- <b>1. 受ける</b> 「01 01 01…」という合図の最後の「11」を待ち、その次から 2 ビットずつ読みます。8 ビットたまるたびに、DMA がメモリーへ運びます。
- <b>2. 終わりに印をつける</b> 1 通が終わるたびに、DMA が今どこに書いていたかを記録します。続けて届いても、境目がわかります。
- <b>3. 送る</b> 合図、中身、次までのすき間（0.96 マイクロ秒）を作ります。
- <b>4、5. 時計を中継する</b> 時計が来たことを、次へ伝えるだけの係です。1 段通すと 2 サイクル遅れるので、送る瞬間をずらせます。

### CPU は、1 ビットずつの仕事をしない

CPU が見るのは、メモリーに並んだ 1 通ごとのデータです。壊れていないかを調べる計算（CRC）も、DMA がデータを写しながら済ませます。宛先や順番の手続きは、Pico SDK に入っている lwIP というライブラリーが受け持ちます。

## 配線

PHY は Microchip の LAN8720A です。LAN のコネクターは、トランスが入った物（パルストランス内蔵の RJ45）を使います。

<img src="img/5_wire.webp" alt="送る 3 本は GP43、44、45 から PHY の 17、18、16 番へ。受ける 3 本は 8、7、11 番から GP33、34、35 へ。14 番の 50 MHz は 33 オームを通して GP25 へ。GP14 を 13 番、GP15 を 12 番へ。PHY の 21、20、23、22 番を LAN のコネクターへ" width="760">

### PHY のまわりに要る部品

|  |  |
|---|---|
| 1、19 番 | フェライトビーズを通した 3.3 V。0.1 µF を 1 個ずつと、10 µF。図の「3.3 V（A）」も同じ線です |
| 9 番 | 3.3 V と 0.1 µF |
| 6 番 | 1 µF と 470 pF。中で作る 1.2 V なので、ほかへつながない |
| 4、5 番 | 25 MHz の水晶（負荷容量 10 pF）。4 番の側に 499 Ω を直列に、水晶の両端に 15 pF ずつ |
| 2 番 | 10 kΩ で<b>必ず GND へ</b>。14 番から 50 MHz を出す設定です。LED をつけるなら、270 Ω を通して GND へ |
| 3 番 | LED をつけるなら、270 Ω を通して GND へ。3.3 V の側へはつながない |
| 7、8、11 番 | 10 kΩ で 3.3 V へ。速さを自動で決める設定です |
| 12 番 | 1.5 kΩ で 3.3 V へ |
| 15 番 | 10 kΩ で 3.3 V へ、10 µF で GND へ。電源を入れて約 0.1 秒で動き出します |
| 20〜23 番 | 49.9 Ω（1%）で、3.3 V（A）へ 1 本ずつ |
| 24 番 | 12.1 kΩ（1%）で GND へ |
| 裏のパッド | GND。10 番は、つながない |

### プリント基板が要ります

50 MHz の線は、長さのばらつきや余分な長さで、読む瞬間がずれます。ブレッドボードでは動きません。PHY をマイコンのすぐ近くに置き、7 本の長さをそろえます。

### LED とボタン

LED は、GP32（43 番）から 330 Ω を通して GND へ。ボタンは、GP16（19 番）と GND の間につなぎます。

## プログラム

起動すると、線がつながるのを待ち、ルーターから番地（IP アドレス）をもらって、UART に `http://192.168.1.50/` のように表示します。同じ LAN の PC かスマートフォンのブラウザーで、その番地を開きます。PC と直接つないだときは、`169.254.` で始まる番地を自分で決めます。

### [rmii.pio](rmii.pio)

```asm
; RMII: 50 MHz の時計に合わせて、2 ビットずつ送り、2 ビットずつ受ける。毎秒 1 億ビット
; 時計は PHY が作り、GP25 に届く。PIO は 150 MHz なので、時計の 1 周期は約 3 サイクル

.define public CLK 25

.program rmii_rx                ; 受ける。IN は RXD0、RXD1、CRS_DV の順
.wrap_target
    mov isr, null               ; 半端なビットを捨てて、次に備える
    wait 1 pin 2                ; だれかが話し始めた (CRS_DV)
    wait 1 pin 1                ; 01 01 01 … と続く合図の、最後の 11
    wait 0 gpio CLK
more:
    wait 1 gpio CLK
    in pins, 2
    wait 1 gpio CLK
    in pins, 2
    jmp pin more                ; CRS_DV が 1 の間、続ける
    irq set 0                   ; 終わった
.wrap

.program rmii_mark              ; 「終わった」を、DMA への合図に変える
.wrap_target
    wait 1 irq 0    [15]        ; 最後のバイトがメモリーに届くまで、少し待つ
    push
.wrap

.program rmii_tx                ; 送る。OUT は TXD0、TXD1。サイドセットは TX_EN
.side_set 1
.wrap_target
    set pins, 1         side 0  ; 合図の 01 を先に出しておく
    out x, 32           side 0  ; 長さ (4 ビットを 1 と数えて、−1)
public tick0:
    wait 1 gpio CLK     side 0      ; 前に残っていた分
public tick1:
    wait 1 gpio CLK     side 0
    nop                 side 1      ; ここから話し始める。01 を 4 回で 1 バイト
public tick2:
    wait 1 gpio CLK     side 1 [1]  ; [1] は、時計の同じ山を 2 回数えないため
public tick3:
    wait 1 gpio CLK     side 1 [1]
public tick4:
    wait 1 gpio CLK     side 1 [1]
more:
public tick5:
    wait 1 gpio CLK     side 1
    out pins, 2         side 1
public tick6:
    wait 1 gpio CLK     side 1
    out pins, 2         side 1
    jmp x-- more        side 1
public tick7:
    wait 1 gpio CLK     side 1  ; 最後の 2 ビットが読まれるまで
    set y, 17           side 0
gap:
    jmp y-- gap         side 0 [7]      ; 次まで 0.96 マイクロ秒あける。イーサネットの決まり
.wrap

.program rmii_relay1            ; 時計を中継して、送る瞬間を 2 サイクル遅らせる
.wrap_target
public edge:
    wait 1 gpio CLK
    irq set 4
.wrap

.program rmii_relay2            ; もう 1 段
.wrap_target
    wait 1 irq 4
    irq set 5
.wrap
```

### [main.c](main.c)

```c
// イーサネットの小さな Web サーバー。ブラウザーから LED をつけ、ボタンの様子を見る
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/unique_id.h"
#include "lwip/autoip.h"
#include "lwip/dhcp.h"
#include "lwip/etharp.h"
#include "lwip/init.h"
#include "lwip/tcp.h"
#include "lwip/timeouts.h"
#include "netif/ethernet.h"
#include "rmii.h"

#define PIN_BUTTON 16
#define PIN_LED    32
#define SPEED_SIZE (4 * 1024 * 1024)    // 速さを測るときに送る量

static struct netif net;

static const char page[] =
  "<!DOCTYPE html><html lang=ja><meta charset=utf-8><meta name=viewport content='width=device-width'>"
  "<title>RP2350B</title><style>body{font:18px sans-serif;margin:2em;background:#14261f;color:#fff}"
  "button{font:inherit;padding:.6em 1.4em;margin:.3em}#b{color:#f0c83c}</style>"
  "<h1>RP2350B</h1><p>LED <button onclick=f('/led?1')>つける</button><button onclick=f('/led?0')>消す</button>"
  "<p>ボタン: <b id=b>?</b><p><button onclick=s()>速さを測る</button> <span id=v></span>"
  "<script>const $=i=>document.getElementById(i),f=u=>fetch(u);"
  "async function t(){try{const j=await(await f('/state')).json();$('b').textContent=j.button?'押している':'離している'}"
  "catch(e){$('b').textContent='返事がありません'}setTimeout(t,300)}t();"
  "async function s(){$('v').textContent='…';const a=performance.now(),n=(await(await f('/speed')).arrayBuffer()).byteLength;"
  "$('v').textContent=(n*8/1000/(performance.now()-a)).toFixed(1)+' Mbps'}</script>";

// ---- Web サーバー。つながった相手 1 人に 1 つずつ ----
typedef struct { bool used; const char *data; uint32_t left; uint32_t zeros; } client;
static client clients[8];

static void finish(struct tcp_pcb *pcb, client *c) {
  tcp_arg(pcb, NULL);
  tcp_recv(pcb, NULL);
  tcp_sent(pcb, NULL);
  tcp_poll(pcb, NULL, 0);
  tcp_err(pcb, NULL);
  c->used = false;
}

static void push(struct tcp_pcb *pcb, client *c) {      // 送れるだけ渡す。残りは、届いた知らせが来てから
  static const uint8_t zeros[TCP_MSS];
  while (c->left || c->zeros) {
    const void *from = c->left ? (const void *)c->data : zeros;
    uint32_t n = c->left ? c->left : MIN(c->zeros, sizeof zeros);
    n = MIN(n, tcp_sndbuf(pcb));
    if (!n || tcp_write(pcb, from, (u16_t)n, 0) != ERR_OK) break;
    if (c->left) { c->data += n; c->left -= n; } else c->zeros -= n;
  }
  tcp_output(pcb);
  if (!c->left && !c->zeros && tcp_close(pcb) == ERR_OK) finish(pcb, c);
}

static void answer(struct tcp_pcb *pcb, client *c, const char *q) {
  char head[200], body[64] = "";
  const char *type = "text/plain";
  uint32_t size;
  if (!strncmp(q, "GET / ", 6)) {
    type = "text/html";
    c->data = page;
    c->left = sizeof page - 1;
  } else if (!strncmp(q, "GET /led?", 9)) {
    gpio_put(PIN_LED, q[9] == '1');
    printf("LED %s\n", q[9] == '1' ? "on" : "off");
  } else if (!strncmp(q, "GET /state ", 11)) {
    type = "application/json";
    snprintf(body, sizeof body, "{\"button\":%d,\"led\":%d}", !gpio_get(PIN_BUTTON), gpio_get(PIN_LED));
  } else if (!strncmp(q, "GET /speed ", 11)) {
    c->zeros = SPEED_SIZE;
  }
  size = c->left + c->zeros + strlen(body);
  int n = snprintf(head, sizeof head, "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %lu\r\n"
    "Cache-Control: no-store\r\nConnection: close\r\n\r\n%s", type, (unsigned long)size, body);
  tcp_write(pcb, head, (u16_t)n, TCP_WRITE_FLAG_COPY);
  push(pcb, c);
}

static err_t on_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err) {
  client *c = arg;
  if (!p) {                             // 相手が先に閉じた
    finish(pcb, c);
    if (tcp_close(pcb) != ERR_OK) { tcp_abort(pcb); return ERR_ABRT; }
    return ERR_OK;
  }
  char q[32];
  q[pbuf_copy_partial(p, q, sizeof q - 1, 0)] = 0;
  tcp_recved(pcb, p->tot_len);
  pbuf_free(p);
  if (!c->left && !c->zeros && !strncmp(q, "GET ", 4)) answer(pcb, c, q);       // 続きの行は読まない
  return ERR_OK;
}

static err_t on_sent(void *arg, struct tcp_pcb *pcb, u16_t len) { push(pcb, arg); return ERR_OK; }
static void on_error(void *arg, err_t err) { ((client *)arg)->used = false; }
static err_t on_idle(void *arg, struct tcp_pcb *pcb) {          // 5 秒ごと。黙ったままの相手は切る
  client *c = arg;
  if (c->left || c->zeros) { push(pcb, c); return ERR_OK; }
  finish(pcb, c);
  tcp_abort(pcb);
  return ERR_ABRT;
}

static err_t on_accept(void *arg, struct tcp_pcb *pcb, err_t err) {
  if (err != ERR_OK || !pcb) return ERR_VAL;
  for (uint i = 0; i < count_of(clients); i++) {
    if (clients[i].used) continue;
    clients[i] = (client){ .used = true };
    tcp_arg(pcb, &clients[i]);
    tcp_recv(pcb, on_recv);
    tcp_sent(pcb, on_sent);
    tcp_err(pcb, on_error);
    tcp_poll(pcb, on_idle, 10);
    return ERR_OK;
  }
  tcp_abort(pcb);
  return ERR_ABRT;
}

// ---- lwIP と rmii.c をつなぐ ----
u32_t sys_now(void) { return to_ms_since_boot(get_absolute_time()); }

static err_t net_output(struct netif *n, struct pbuf *p) { rmii_send(p); return ERR_OK; }

static err_t net_init(struct netif *n) {
  pico_unique_board_id_t id;
  pico_get_unique_board_id(&id);
  n->hwaddr_len = 6;
  memcpy(n->hwaddr, id.id + 2, 6);
  n->hwaddr[0] = 0x02;                  // 自分で決めた番号、という印
  n->mtu = 1500;
  n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
  n->output = etharp_output;
  n->linkoutput = net_output;
  n->hostname = "rp2350b";
  return ERR_OK;
}

static void on_address(struct netif *n) {
  if (!ip4_addr_isany_val(*netif_ip4_addr(n))) printf("http://%s/\n", ip4addr_ntoa(netif_ip4_addr(n)));
}

int main(void) {
  stdio_init_all();
  gpio_init(PIN_BUTTON);
  gpio_pull_up(PIN_BUTTON);
  gpio_init(PIN_LED);
  gpio_set_dir(PIN_LED, GPIO_OUT);

  if (!rmii_start()) {
    printf("PHY not found\n");
    while (true) tight_loop_contents();
  }
  printf("PHY OK. phase %d (", rmii_phase);
  for (int i = 0; i < 6; i++) printf(i ? " %d" : "%d", rmii_score[i]);
  printf(" / %d)\n", RMII_TRIES);

  lwip_init();
  netif_add_noaddr(&net, NULL, net_init, ethernet_input);
  netif_set_status_callback(&net, on_address);
  netif_set_default(&net);
  netif_set_up(&net);
  dhcp_start(&net);
  struct tcp_pcb *pcb = tcp_new();
  tcp_bind(pcb, IP_ANY_TYPE, 80);
  tcp_accept(tcp_listen(pcb), on_accept);

  absolute_time_t next = get_absolute_time();
  while (true) {
    struct pbuf *p;
    while ((p = rmii_receive())) if (net.input(p, &net) != ERR_OK) pbuf_free(p);
    sys_check_timeouts();
    if (time_reached(next)) {           // 0.2 秒ごとに、線がつながっているか見る
      next = make_timeout_time_ms(200);
      bool link = rmii_link();
      if (link != netif_is_link_up(&net)) {
        printf(link ? "link up\n" : "link down\n");
        if (link) netif_set_link_up(&net); else netif_set_link_down(&net);
      }
    }
  }
}
```

<details>
<summary>rmii.c（PIO と DMA の準備、送る瞬間の選び方）</summary>

```c
// PIO で作る、100 Mbps のイーサネット。PIO がビットを、DMA がメモリーを受け持つ
#include <string.h>
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"
#include "rmii.h"
#include "rmii.pio.h"

#define PIN_MDC   14
#define PIN_MDIO  15
#define PIN_RXD   33        // RXD0、RXD1、CRS_DV
#define PIN_TXD   43        // TXD0、TXD1、TX_EN

#define RX   pio0
#define TX   pio1
enum { SM_RX, SM_MARK };                // pio0
enum { SM_TX, SM_RELAY1, SM_RELAY2 };   // pio1

#define RING_BITS 14                    // 受ける輪。16 KB で、一番長いフレームが 10 個入る
#define RING      (1u << RING_BITS)
#define ENDS_BITS 5                     // 終わりの場所の輪。32 個
#define ENDS      (1u << ENDS_BITS)
#define FRAME_MAX 1514                  // 宛先からデータの終わりまで

static uint8_t ring[RING] __attribute__((aligned(RING)));
static uint32_t ends[ENDS] __attribute__((aligned(ENDS * 4)));
static uint32_t txbuf[2][1 + (10 + FRAME_MAX + 4 + 3) / 4];
static uint ends_out, rx_from, tx_next, tx_offset, relay_offset;
static int dma_rx, dma_pop, dma_mark, dma_tx, dma_copy;

uint32_t rmii_bad;
int rmii_phase, rmii_score[6];

// ---- PHY の設定。MDC と MDIO の 2 本で、ゆっくり話す ----
static uint32_t mdio_bits(uint32_t out, int n, bool drive) {
  uint32_t in = 0;
  gpio_set_dir(PIN_MDIO, drive);
  while (n--) {
    gpio_put(PIN_MDIO, out >> n & 1);
    busy_wait_us_32(1);
    in = in << 1 | gpio_get(PIN_MDIO);
    gpio_put(PIN_MDC, 1);
    busy_wait_us_32(1);
    gpio_put(PIN_MDC, 0);
  }
  return in;
}

static uint16_t phy_read(uint reg) {    // PHY の番地は 0
  mdio_bits(0xffffffff, 32, true);
  mdio_bits(0x1800 | reg, 14, true);       // 01 10、番地 5 ビット、レジスター 5 ビット
  mdio_bits(0, 2, false);
  return (uint16_t)mdio_bits(0, 16, false);
}

static void phy_write(uint reg, uint16_t v) {
  mdio_bits(0xffffffff, 32, true);
  mdio_bits(0x5002u << 16 | reg << 18 | v, 32, true);
  gpio_set_dir(PIN_MDIO, false);
}

bool rmii_link(void) { return phy_read(1) & 1 << 2; }

// ---- 送る瞬間を選ぶ ----
// 時計の立ち上がりで動くか、立ち下がりで動くか。中継を何段通すか。組み合わせると、約 3.3 ns ずつずれた 6 通りになる
static void set_phase(int n) {
  static const struct { uint8_t fall, relays; } way[6] = { { 0, 0 }, { 1, 1 }, { 0, 2 }, { 1, 0 }, { 0, 1 }, { 1, 2 } };
  static const uint8_t ticks[] = { rmii_tx_offset_tick0, rmii_tx_offset_tick1, rmii_tx_offset_tick2, rmii_tx_offset_tick3,
    rmii_tx_offset_tick4, rmii_tx_offset_tick5, rmii_tx_offset_tick6, rmii_tx_offset_tick7 };
  uint relays = way[n].relays;
  uint clock = pio_encode_wait_gpio(!way[n].fall, CLK - 16);            // GPIO の番号は 16 から数える
  uint tick = relays ? pio_encode_wait_irq(true, false, 3 + relays) : clock;
  pio_set_sm_mask_enabled(TX, 7, false);
  TX->instr_mem[relay_offset] = clock;
  for (uint i = 0; i < count_of(ticks); i++) {  // 待つ相手だけを書き換える。サイドセットと待ち時間は残す
    uint wait = i == 0 && !relays ? pio_encode_wait_gpio(way[n].fall, CLK - 16) : tick;     // 中継なしなら、まず反対側へ動くのを待つ
    TX->instr_mem[tx_offset + ticks[i]] = (rmii_tx_program_instructions[ticks[i]] & 0x1f00) | wait;
  }
  pio_set_sm_mask_enabled(TX, 1u << SM_TX | (relays > 0) << SM_RELAY1 | (relays > 1) << SM_RELAY2, true);
  rmii_phase = n;
}

// ---- メモリーを写しながら、DMA に検査の値 (CRC-32) を計算させる ----
static void crc_begin(void) {
  dma_sniffer_enable(dma_copy, DMA_SNIFF_CTRL_CALC_VALUE_CRC32R, true);
  dma_sniffer_set_output_reverse_enabled(true);
  dma_sniffer_set_output_invert_enabled(true);
  dma_sniffer_set_data_accumulator(0xffffffff);
}

static void crc_copy(void *to, const void *from, uint n, bool step, uint wrap_bits) {
  dma_channel_config c = dma_channel_get_default_config(dma_copy);
  channel_config_set_transfer_data_size(&c, DMA_SIZE_8);
  channel_config_set_read_increment(&c, step);
  channel_config_set_write_increment(&c, true);
  channel_config_set_ring(&c, false, wrap_bits);
  channel_config_set_sniff_enable(&c, true);
  dma_channel_configure(dma_copy, &c, to, from, n, true);
  dma_channel_wait_for_finish_blocking(dma_copy);
}

// ---- 送る ----
void rmii_send(const struct pbuf *p) {
  static const uint8_t zero = 0;
  uint len = p->tot_len, all = MAX(len, 60);    // 短いフレームは 60 バイトまで 0 で埋める
  if (len > FRAME_MAX) return;
  uint32_t *buf = txbuf[tx_next];
  uint8_t *b = (uint8_t *)(buf + 1);
  uint head = 6 + ((1 - all) & 3);              // 合図の長さで、全体を 4 の倍数にそろえる。残りの 1 バイトは PIO が出す
  memset(b, 0x55, head);
  b += head;
  *b++ = 0xd5;
  crc_begin();
  for (const struct pbuf *q = p; q; q = q->next) {
    crc_copy(b, q->payload, q->len, true, 0);
    b += q->len;
  }
  if (all > len) { crc_copy(b, &zero, all - len, false, 0); b += all - len; }
  uint32_t crc = dma_sniffer_get_data_accumulator();
  memcpy(b, &crc, 4);
  uint bytes = head + 1 + all + 4;
  buf[0] = 2 * bytes - 1;
  dma_channel_wait_for_finish_blocking(dma_tx);         // 前のフレームを渡し終わるまで。間隔は PIO が守る
  dma_channel_transfer_from_buffer_now(dma_tx, buf, 1 + bytes / 4);
  tx_next ^= 1;
}

// ---- 受ける ----
// 次のフレームの長さ。なければ 0。始まりの場所は *from に入れる
static uint next_frame(uint *from) {
  uint in = (dma_hw->ch[dma_mark].write_addr - (uint32_t)(uintptr_t)ends) / 4 % ENDS;
  if (ends_out == in) return 0;
  uint end = ends[ends_out] % RING;
  ends_out = (ends_out + 1) % ENDS;
  *from = rx_from;
  rx_from = end;
  return (end - *from) % RING;
}

static bool copy_frame(uint8_t *to, uint from, uint len) {      // 写して、検査の値が合えば true
  uint32_t crc = 0;
  crc_begin();
  crc_copy(to, ring + from, len, true, RING_BITS);
  for (int i = 0; i < 4; i++) crc |= (uint32_t)ring[(from + len + i) % RING] << 8 * i;
  return crc == dma_sniffer_get_data_accumulator();
}

struct pbuf *rmii_receive(void) {
  uint from, len;
  while ((len = next_frame(&from))) {
    if (len < 64 || len > FRAME_MAX + 4) { rmii_bad++; continue; }
    struct pbuf *p = pbuf_alloc(PBUF_RAW, (u16_t)(len - 4), PBUF_RAM);
    if (!p) continue;                           // メモリーが足りなければ捨てる。相手が送り直す
    if (copy_frame(p->payload, from, len - 4)) return p;
    pbuf_free(p);
    rmii_bad++;
  }
  return NULL;
}

// ---- 6 通りを試す。PHY に、送った物をそのまま返してもらう ----
static int try_phase(int n) {
  static uint8_t data[128], back[sizeof data];
  struct pbuf p = { .payload = data, .len = sizeof data, .tot_len = sizeof data };
  uint32_t seed = 1;
  int good = 0;
  set_phase(n);
  for (int i = 0; i < RMII_TRIES; i++) {
    uint from, len;
    for (uint k = 0; k < sizeof data; k++) { seed = seed * 1103515245 + 12345; data[k] = (uint8_t)(seed >> 16); }
    busy_wait_us_32(3);
    while (next_frame(&from)) tight_loop_contents();            // 前の残りを捨てる
    rmii_send(&p);
    uint32_t t = time_us_32();
    while (!(len = next_frame(&from)) && time_us_32() - t < 40) tight_loop_contents();
    good += len == sizeof data + 4 && copy_frame(back, from, sizeof data) && !memcmp(data, back, sizeof data);
  }
  return good;
}

static void tune(void) {
  phy_write(0, 0x6100);                         // 折り返し、100 Mbps、全二重
  sleep_ms(5);
  for (int n = 0; n < 6; n++) rmii_score[n] = try_phase(n);
  int best = 0, top = -1;
  for (int n = 0; n < 6; n++) {                 // 一番よく届いた所。同じなら、両隣もよい所
    int v = rmii_score[n] * 1000 + rmii_score[(n + 1) % 6] + rmii_score[(n + 5) % 6];
    if (v > top) { top = v; best = n; }
  }
  set_phase(best);
}

// ---- 準備 ----
static void start_rx(void) {
  pio_set_gpio_base(RX, 16);
  for (uint p = PIN_RXD; p < PIN_RXD + 3; p++) { gpio_init(p); gpio_disable_pulls(p); }
  gpio_init(CLK);
  gpio_disable_pulls(CLK);

  dma_channel_config c = dma_channel_get_default_config(dma_rx);        // バイトを輪に書き続ける。終わりはない
  channel_config_set_transfer_data_size(&c, DMA_SIZE_8);
  channel_config_set_read_increment(&c, false);
  channel_config_set_write_increment(&c, true);
  channel_config_set_ring(&c, true, RING_BITS);
  channel_config_set_dreq(&c, pio_get_dreq(RX, SM_RX, false));
  channel_config_set_high_priority(&c, true);
  dma_channel_configure(dma_rx, &c, ring, (io_rw_8 *)&RX->rxf[SM_RX] + 3, dma_encode_endless_transfer_count(), true);

  static uint32_t dummy;                        // 終わるたびに 1 回。FIFO を空にして、次の DMA を呼ぶ
  c = dma_channel_get_default_config(dma_pop);
  channel_config_set_read_increment(&c, false);
  channel_config_set_dreq(&c, pio_get_dreq(RX, SM_MARK, false));
  channel_config_set_chain_to(&c, dma_mark);
  dma_channel_configure(dma_pop, &c, &dummy, &RX->rxf[SM_MARK], 1, false);

  c = dma_channel_get_default_config(dma_mark); // 受ける DMA が今どこに書いているかを、記録する
  channel_config_set_read_increment(&c, false);
  channel_config_set_write_increment(&c, true);
  channel_config_set_ring(&c, true, ENDS_BITS + 2);
  channel_config_set_chain_to(&c, dma_pop);
  dma_channel_configure(dma_mark, &c, ends, &dma_hw->ch[dma_rx].write_addr, 1, false);
  dma_channel_start(dma_pop);

  uint off = pio_add_program(RX, &rmii_mark_program);
  pio_sm_config s = rmii_mark_program_get_default_config(off);
  pio_sm_init(RX, SM_MARK, off, &s);
  off = pio_add_program(RX, &rmii_rx_program);
  s = rmii_rx_program_get_default_config(off);
  sm_config_set_in_pins(&s, PIN_RXD);
  sm_config_set_jmp_pin(&s, PIN_RXD + 2);
  sm_config_set_in_shift(&s, true, true, 8);
  sm_config_set_fifo_join(&s, PIO_FIFO_JOIN_RX);
  pio_sm_init(RX, SM_RX, off, &s);
  pio_set_sm_mask_enabled(RX, 1u << SM_RX | 1u << SM_MARK, true);
}

static void start_tx(void) {
  pio_set_gpio_base(TX, 16);
  relay_offset = pio_add_program(TX, &rmii_relay1_program);
  pio_sm_config s = rmii_relay1_program_get_default_config(relay_offset);
  pio_sm_init(TX, SM_RELAY1, relay_offset, &s);
  uint off = pio_add_program(TX, &rmii_relay2_program);
  s = rmii_relay2_program_get_default_config(off);
  pio_sm_init(TX, SM_RELAY2, off, &s);

  tx_offset = pio_add_program(TX, &rmii_tx_program);
  s = rmii_tx_program_get_default_config(tx_offset);
  sm_config_set_out_pins(&s, PIN_TXD, 2);
  sm_config_set_set_pins(&s, PIN_TXD, 2);
  sm_config_set_sideset_pins(&s, PIN_TXD + 2);
  sm_config_set_out_shift(&s, true, true, 32);
  sm_config_set_fifo_join(&s, PIO_FIFO_JOIN_TX);
  for (uint p = PIN_TXD; p < PIN_TXD + 3; p++) {
    pio_gpio_init(TX, p);
    gpio_set_slew_rate(p, GPIO_SLEW_RATE_FAST);
  }
  pio_sm_set_consecutive_pindirs(TX, SM_TX, PIN_TXD, 3, true);
  pio_sm_init(TX, SM_TX, tx_offset, &s);

  dma_channel_config c = dma_channel_get_default_config(dma_tx);
  channel_config_set_dreq(&c, pio_get_dreq(TX, SM_TX, true));
  channel_config_set_high_priority(&c, true);
  dma_channel_configure(dma_tx, &c, &TX->txf[SM_TX], NULL, 0, false);
}

bool rmii_start(void) {
  gpio_init(PIN_MDC);
  gpio_set_dir(PIN_MDC, true);
  gpio_init(PIN_MDIO);
  int ms = 0;
  while (phy_read(2) != 0x0007) {               // PHY のリセットは、電源を入れて約 0.1 秒で解ける
    if (++ms > 500) return false;
    sleep_ms(1);
  }
  phy_write(0, 0x8000);                         // 設定を最初に戻す
  sleep_ms(1);
  while (phy_read(0) & 0x8000) tight_loop_contents();

  dma_rx = dma_claim_unused_channel(true);
  dma_pop = dma_claim_unused_channel(true);
  dma_mark = dma_claim_unused_channel(true);
  dma_tx = dma_claim_unused_channel(true);
  dma_copy = dma_claim_unused_channel(true);
  start_rx();
  start_tx();
  tune();
  phy_write(4, 0x0101);                         // 相手には「100 Mbps の全二重だけ」と伝える
  phy_write(0, 0x1200);                         // 相手と相談を始める
  return true;
}
```

</details>

<details>
<summary>rmii.h</summary>

```c
// PIO で作る、100 Mbps のイーサネット (PHY は LAN8720A)
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "lwip/pbuf.h"

bool rmii_start(void);                  // PHY が見つからなければ false
bool rmii_link(void);                   // 相手とつながっているか
void rmii_send(const struct pbuf *p);   // 宛先から始まるフレームを送る。詰めものと検査の値は付ける
struct pbuf *rmii_receive(void);        // 届いたフレーム。なければ NULL

extern uint32_t rmii_bad;               // 壊れていて捨てた数
extern int rmii_phase, rmii_score[6];   // 送る瞬間の 6 通りと、試験で正しく届いた数
#define RMII_TRIES 200
```

</details>

<details>
<summary>lwipopts.h（lwIP の設定）</summary>

```c
// lwIP (通信の手順を受け持つライブラリー) の設定
#pragma once
#define NO_SYS                      1       // OS なし
#define SYS_LIGHTWEIGHT_PROT        0
#define LWIP_SOCKET                 0
#define LWIP_NETCONN                0
#define MEM_ALIGNMENT               4
#define MEM_SIZE                    (40 * 1024)
#define MEMP_NUM_TCP_PCB            12
#define MEMP_NUM_TCP_SEG            40
#define PBUF_POOL_SIZE              4       // 受けたフレームは PBUF_RAM に置く
#define TCP_MSS                     1460
#define TCP_WND                     (4 * TCP_MSS)
#define TCP_SND_BUF                 (12 * TCP_MSS)
#define TCP_SND_QUEUELEN            36
#define TCP_MSL                     1000    // 閉じた後の待ち時間を短くする
#define LWIP_ARP                    1
#define LWIP_ETHERNET               1
#define LWIP_ICMP                   1
#define LWIP_RAW                    1
#define LWIP_DHCP                   1
#define LWIP_AUTOIP                 1       // DHCP がいなければ 169.254.x.x にする
#define LWIP_DHCP_AUTOIP_COOP       1
#define LWIP_DHCP_AUTOIP_COOP_TRIES 3
#define LWIP_NETIF_HOSTNAME         1
#define LWIP_NETIF_STATUS_CALLBACK  1
#define LWIP_STATS                  0
```

</details>

<details>
<summary>CMakeLists.txt</summary>

```cmake
cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(ether C CXX ASM)
pico_sdk_init()

add_executable(ether main.c rmii.c)
pico_generate_pio_header(ether ${CMAKE_CURRENT_LIST_DIR}/rmii.pio)
target_include_directories(ether PRIVATE ${CMAKE_CURRENT_LIST_DIR})     # lwipopts.h
target_link_libraries(ether pico_stdlib pico_unique_id hardware_pio hardware_dma
  pico_lwip_core pico_lwip_core4 pico_lwip_netif pico_lwip_arch)
pico_add_extra_outputs(ether)
```

</details>

### ビルド

リポジトリのいちばん上のフォルダーで、次のように実行します（Pico SDK 2.3.0）。

```sh
cmake -S pio/ether -B build/ether -G Ninja -DPICO_BOARD=rp2350b_board -DPICO_BOARD_HEADER_DIRS=$PWD/boards
cmake --build build/ether
```

`build/ether/` にできた `.uf2` を、BOOTSEL で書き込みます。環境変数 `PICO_SDK_PATH` の設定は、[リポジトリの README](../../README.md#ビルド) にあります。

<b>この例は、同じソースを RISC-V 用にビルドし、PC 上の模擬実行で動かして確かめました。</b> PIO と DMA を 1 サイクルずつ動かし、PHY はデータシートの時間どおりに振る舞わせています。番地をもらう、ping に答える、ページを見せる、LED をつける、4 MB を間違いなく送る、の 5 つが通りました。Arm 用は、ビルドまでです。速さは、試作品で測ってからお知らせします。

## 使う前に知っておきたいこと

- <b>市販の LAN8720 の基板は、そのままでは動かない物があります。</b> 50 MHz の発振器を載せ、その時計を PHY に入れる物が多いためです。この方式では、データの出る瞬間が遅れて、このプログラムの読む瞬間と合いません。水晶が 25 MHz で、14 番ピンから 50 MHz が出る物を使います。
- <b>10 Mbps の相手とは、つながりません。</b> 100 Mbps の全二重だけに対応しています。今のルーターやハブなら、ふつうは自動で合わせてくれます。
- <b>規格の端の値が重なると、6 通りのどれも合わないことがあります。</b> 時計の 1 と 0 の長さの比が 40 対 60 まで偏ると、模擬実行では、遅れの値によってフレームの約 14% が届きませんでした。届かなかった分は送り直しますが、遅くなります。起動したときに表示する 6 つの数に 200 があれば、心配いりません。
- <b>暗号化も、パスワードもありません。</b> 同じ LAN にいる人は、だれでも LED を動かせます。インターネットには公開しないでください。
- <b>電源に余裕を持たせます。</b> PHY だけで最大約 54 mA 使います。ほかに、トランスへ流れる電流も要ります。

---

[サンプルの一覧へ戻る](../../README.md)
