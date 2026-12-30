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
