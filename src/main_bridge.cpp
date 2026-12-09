// VicTouch battery bridge: an ESP32-S3 dev board (no screen) in the caravan that reads the
// WattCycle batteries over Bluetooth (wattcycle.cpp) and sends them to the GX device over
// MQTT (bridge.cpp), where they show up in Venus OS, VRM and on every VicTouch screen.
//
// Set up from a phone like the screens: join Wi-Fi "VicTouch-Bridge", fill in Wi-Fi and the
// GX device's address. Hold the BOOT button for 5 seconds to wipe all settings.
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "model.h"
#include "net.h"
#include "ota.h"
#include "victron.h"
#include "wattcycle.h"

static const char* TAG = "bridge";

// net.cpp's page asks for these; the bridge has no Victron readings of its own
static Live blankLive;
Live liveGet() { return blankLive; }
void liveSet(const Live&) {}

static constexpr gpio_num_t BOOT_PIN = GPIO_NUM_0;

extern "C" void app_main() {
  ESP_LOGI(TAG, "VicTouch battery bridge " EH_VERSION);
  gpio_config_t io = {};
  io.pin_bit_mask = 1ULL << BOOT_PIN;
  io.mode = GPIO_MODE_INPUT;
  io.pull_up_en = GPIO_PULLUP_ENABLE;
  gpio_config(&io);

  net::begin();
  ota::begin();
  wattcycle::begin();
  victron::begin();

  uint32_t heldMs = 0;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(100));
    heldMs = gpio_get_level(BOOT_PIN) == 0 ? heldMs + 100 : 0;
    if (heldMs >= 5000) {
      ESP_LOGW(TAG, "BOOT held for 5 s: wiping the settings");
      net::factoryReset();
    }
  }
}
