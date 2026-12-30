// CAN 2.0 の送受信。1 ビットごとの処理を、コア 1 が受け持つ
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
  uint32_t id;              // 送るのは 11 ビットの ID だけ。受けるのは 29 ビットも
  bool ext, remote;
  uint8_t len, data[8];
} can_frame;

void can_start(unsigned pin_tx, unsigned pin_rx, unsigned bitrate);
bool can_send(const can_frame *f);      // 前の分をまだ送れていなければ false
bool can_receive(can_frame *f);         // 届いていなければ false
bool can_stopped(void);                 // 失敗が続いて、送受信をやめた
