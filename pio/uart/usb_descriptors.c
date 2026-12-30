// シリアルポート 5 つの複合デバイス
#include "pico/unique_id.h"
#include "tusb.h"

static const tusb_desc_device_t device = {
  .bLength = sizeof(tusb_desc_device_t), .bDescriptorType = TUSB_DESC_DEVICE,
  .bcdUSB = 0x0200,
  .bDeviceClass = TUSB_CLASS_MISC,           // この 3 行で「複合デバイス」と伝える
  .bDeviceSubClass = MISC_SUBCLASS_COMMON,
  .bDeviceProtocol = MISC_PROTOCOL_IAD,
  .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
  .idVendor = 0xCafe, .idProduct = 0x4005,   // 試作用の仮の番号。製品には自分の番号を使う
  .bcdDevice = 0x0100,
  .iManufacturer = 1, .iProduct = 2, .iSerialNumber = 3, .bNumConfigurations = 1
};

// ポート 1 つ = インターフェース 2 個 + エンドポイント 3 個
#define PORT(n) TUD_CDC_DESCRIPTOR(2*(n), 4+(n), 0x81+2*(n), 8, 0x02+2*(n), 0x82+2*(n), 64)
#define TOTAL   (TUD_CONFIG_DESC_LEN + CFG_TUD_CDC * TUD_CDC_DESC_LEN)

static const uint8_t config[] = {
  TUD_CONFIG_DESCRIPTOR(1, 2 * CFG_TUD_CDC, 0, TOTAL, 0, 100),
  PORT(0), PORT(1), PORT(2), PORT(3), PORT(4)
};
TU_VERIFY_STATIC(sizeof config == TOTAL, "ポートの数が合わない");

static const char *const text[] = {
  "", "RP2350B Board", "4ch UART to USB", "", "MOTOR", "SENSOR", "RADIO", "POWER", "ALL"
};

const uint8_t *tud_descriptor_device_cb(void) { return (const uint8_t *)&device; }
const uint8_t *tud_descriptor_configuration_cb(uint8_t index) { (void)index; return config; }

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t lang) {
  static uint16_t out[33];
  char id[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
  (void)lang;
  if (index >= TU_ARRAY_SIZE(text)) return NULL;
  uint n = 0;
  if (index == 0) out[++n] = 0x0409;
  else {
    const char *s = text[index];
    if (index == 3) { pico_get_unique_board_id_string(id, sizeof id); s = id; }
    while (s[n] && n < 32) { out[n + 1] = s[n]; n++; }
  }
  out[0] = (uint16_t)(TUSB_DESC_STRING << 8 | (2 * n + 2));
  return out;
}
