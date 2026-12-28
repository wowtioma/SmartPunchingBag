#include "reader.h"
#include "driver/rc522_spi.h"
#include "rc522.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace {
QueueHandle_t scans;
void onCard(void*, esp_event_base_t, int32_t, void* data) {
    auto* event = static_cast<rc522_picc_state_changed_event_t*>(data);
    if (event->picc->state != RC522_PICC_STATE_ACTIVE) return;
    Card card{};
    if (rc522_picc_uid_to_str(&event->picc->uid, card.uid, sizeof(card.uid)) == ESP_OK)
        xQueueOverwrite(scans, &card);
}
}

void startReader() {
    scans = xQueueCreate(1, sizeof(Card));
    ESP_ERROR_CHECK(scans ? ESP_OK : ESP_ERR_NO_MEM);
    static spi_bus_config_t bus{};
    bus.miso_io_num = 19;
    bus.mosi_io_num = 23;
    bus.sclk_io_num = 18;
    bus.quadwp_io_num = bus.quadhd_io_num = -1;
    static rc522_spi_config_t spi{};
    spi.host_id = SPI3_HOST;
    spi.dma_chan = SPI_DMA_DISABLED;
    spi.bus_config = &bus;
    spi.dev_config.clock_speed_hz = 2000000;
    spi.dev_config.spics_io_num = 5;
    spi.dev_config.queue_size = 7;
    spi.dev_config.flags = SPI_DEVICE_HALFDUPLEX;
    spi.rst_io_num = GPIO_NUM_27;
    rc522_driver_handle_t driver;
    ESP_ERROR_CHECK(rc522_spi_create(&spi, &driver));
    ESP_ERROR_CHECK(rc522_driver_install(driver));
    rc522_handle_t reader;
    rc522_config_t config{};
    config.driver = driver;
    ESP_ERROR_CHECK(rc522_create(&config, &reader));
    ESP_ERROR_CHECK(rc522_register_events(reader, RC522_EVENT_PICC_STATE_CHANGED, onCard, nullptr));
    while (rc522_start(reader) != ESP_OK) {
        ESP_LOGW("bag", "RC522 unavailable. Check SPI, RST and power.");
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    ESP_LOGI("bag", "RC522 ready");
}

bool takeCard(Card& card) {
    return xQueueReceive(scans, &card, 0) == pdTRUE;
}
