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
