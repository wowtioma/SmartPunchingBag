#include <initializer_list>
#include <cmath>
#include "esp_timer.h"
#include "reader.h"
#include "results.h"
#include "impact_filter.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace {
constexpr char tag[] = "bag";
constexpr int timeoutMs = 50;
constexpr float bagMassKg = 40.0f;
constexpr float standardGravity = 9.80665f; // m/s² per g

bool readRegisters(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t* out, size_t size) {
    return i2c_master_transmit_receive(dev, &reg, 1, out, size, timeoutMs) == ESP_OK;
}

bool writeRegister(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value) {
    const uint8_t command[] = {reg, value};
    return i2c_master_transmit(dev, command, sizeof(command), timeoutMs) == ESP_OK;
}

i2c_master_dev_handle_t connectSensor(i2c_master_bus_handle_t bus) {
    for (uint16_t address : {0x68, 0x69}) {
        if (i2c_master_probe(bus, address, timeoutMs) != ESP_OK) continue;
        i2c_device_config_t config{};
        config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        config.device_address = address;
        config.scl_speed_hz = 100000;
        i2c_master_dev_handle_t dev;
        ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &config, &dev));
        uint8_t id;
        if (!readRegisters(dev, 0x75, &id, 1)) {
            ESP_LOGW(tag, "WHO_AM_I read failed at 0x%02x", unsigned(address));
        } else if (id != 0x68 && id != 0x70) {
            ESP_LOGW(tag, "Unexpected WHO_AM_I=0x%02x at 0x%02x", unsigned(id), unsigned(address));
        } else if (writeRegister(dev, 0x6B, 1)) {
            vTaskDelay(pdMS_TO_TICKS(100));
            if (writeRegister(dev, 0x1C, 0x18) && writeRegister(dev, 0x1A, 1)
                && writeRegister(dev, 0x19, 1)) { // ±16 g, 1 kHz / 2
                ESP_LOGI(tag, "%s ready at 0x%02x (WHO_AM_I=0x%02x)",
                         id == 0x70 ? "MPU-6500" : "MPU-6050", unsigned(address), unsigned(id));
                return dev;
            }
        }
        ESP_ERROR_CHECK(i2c_master_bus_rm_device(dev));
    }
    return nullptr;
}

float axisG(const uint8_t* bytes) {
    return static_cast<int16_t>((uint16_t(bytes[0]) << 8) | bytes[1]) / 2048.0f;
}
}

extern "C" void app_main() {
    i2c_master_bus_config_t config{};
    config.i2c_port = I2C_NUM_0;
    config.sda_io_num = GPIO_NUM_21;
    config.scl_io_num = GPIO_NUM_22;
    config.clk_source = I2C_CLK_SRC_DEFAULT;
    config.glitch_ignore_cnt = 7;
    config.flags.enable_internal_pullup = true;
    i2c_master_bus_handle_t bus;
    ESP_ERROR_CHECK(i2c_new_master_bus(&config, &bus));
    startResults();
    startReader();
    unsigned long count = 0;
    Card owner{};
    bool armed = false;
    while (true) {
        auto dev = connectSensor(bus);
        if (!dev) {
            ESP_LOGW(tag, "Accelerometer unavailable, retrying");
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        uint8_t data[6];
        bool measuring = false;
        int samples = 0;
        float gravity[3]{};
        float peak = 0;
        ImpactFilter filter;
        float rawHistory[7]{};
        unsigned historyIndex = 0;
        float rawPeak = 0;
        int64_t start = 0, quietSince = 0;
        TickType_t wake = xTaskGetTickCount();
        while (readRegisters(dev, 0x3B, data, sizeof(data))) {
            const int64_t now = esp_timer_get_time();
            float squared = 0;
            float delta[3];
            for (int axis = 0; axis < 3; ++axis) {
                delta[axis] = axisG(data + 2*axis) - gravity[axis];
                squared += delta[axis] * delta[axis];
            }
            const float acceleration = std::sqrt(squared);
            if (samples < 150) {
                ++samples;
                for (int axis = 0; axis < 3; ++axis) gravity[axis] += delta[axis] / samples;
                if (samples == 150) {
                    if (armed) ESP_LOGI(tag, "Связь восстановлена. Карта %s. Делайте удар!", owner.uid);
                    else ESP_LOGI(tag, "Поднесите карту или брелок");
                }
            } else {
                rawHistory[historyIndex] = acceleration;
                historyIndex = (historyIndex + 1) % 7;
                const float filtered = filter.update(acceleration);
                Card scanned{};
                if (takeCard(scanned) && !armed) {
                    if (hasResultSpace()) {
                        owner = scanned;
                        armed = true;
                        ESP_LOGI(tag, "Карта %s. Делайте удар!", owner.uid);
                    } else {
                        ESP_LOGW(tag, "Очередь заполнена. Восстановите связь с Supabase.");
                    }
                }
                if (armed && !measuring && filtered >= 1.2f) {
                    measuring = true;
                    start = now;
                    quietSince = 0;
                    peak = filtered;
                    rawPeak = 0;
                    for (float value : rawHistory) rawPeak = std::max(rawPeak, value);
                }
                if (measuring) {
                    peak = std::max(peak, filtered);
                    rawPeak = std::max(rawPeak, acceleration);
                    if (filtered >= 0.45f) quietSince = 0;
                    else if (!quietSince) quietSince = now;
                    if (quietSince && now - quietSince >= 40000) {
                        const float estimatedForceN = bagMassKg * peak * standardGravity;
                        ESP_LOGI(tag, "Удар №%lu | карта %s | пик после фильтра %.2f g | исходный пик %.2f g | оценка силы ≈%.0f Н | длительность %.1f мс",
                                 ++count, owner.uid, peak, rawPeak, estimatedForceN, (quietSince - start) / 1000.0);
                        if (!saveResult(count, owner.uid, peak, bagMassKg, (quietSince - start) / 1000.0))
                            ESP_LOGE(tag, "Результат не сохранён");
                        armed = measuring = false;
                        ESP_LOGI(tag, "Для следующего удара поднесите карту снова");
                    } else if (now - start >= 2000000) {
                        ESP_LOGW(tag, "Движение дольше 2 с. Остановите датчик и поднесите карту снова");
                        armed = measuring = false;
                    }
                } else {
                    for (int axis = 0; axis < 3; ++axis) gravity[axis] += 0.006f * delta[axis];
                }
            }
            xTaskDelayUntil(&wake, pdMS_TO_TICKS(2));
        }
        ESP_LOGW(tag, "Accelerometer read failed, reconnecting");
        if (measuring) ESP_LOGW(tag, "Неполный замер отброшен. Дождитесь восстановления датчика");
        ESP_ERROR_CHECK(i2c_master_bus_rm_device(dev));
    }
}
