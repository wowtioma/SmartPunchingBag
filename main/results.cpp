#include "results.h"
#include <cstdio>
#include <cstring>
#include <ctime>
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs_flash.h"

extern const char* const wifiName;
extern const char* const wifiPassword;
extern const char* const projectUrl;
extern const char* const publishableKey;
extern const char* const deviceToken;
extern const char supabaseRoot[] asm("_binary_gts_root_r4_pem_start");

namespace {
constexpr char tag[] = "results";
constexpr unsigned capacity = 16;
struct Hit {
    char id[37], uid[31];
    unsigned long number;
    float peak, mass, duration;
};
struct Queue {
    unsigned head, size;
    Hit hits[capacity];
};
Queue pending{};
Queue draft{}; 
nvs_handle_t storage;
SemaphoreHandle_t lock;


bool commit(const Queue& next) {
    esp_err_t err = nvs_set_blob(storage, "queue_v1", &next, sizeof(next));
    if (err == ESP_OK) err = nvs_commit(storage);
    if (err != ESP_OK) {
        ESP_LOGE(tag, "Queue write: %s", esp_err_to_name(err));
        return false;
    }
    pending = next;
    return true;
}

bool upload(const Hit& h) {
    char url[180], body[300];
    snprintf(url, sizeof(url), "%s/rest/v1/rpc/record_bag_hit", projectUrl);
    snprintf(body, sizeof(body),
             "{\"p_event\":\"%s\",\"p_card\":\"%s\",\"p_number\":%lu,"
             "\"p_peak\":%.6f,\"p_mass\":%.3f,\"p_duration\":%.3f}",
             h.id,h.uid,h.number,h.peak,h.mass,h.duration);
    esp_http_client_config_t config{};
    config.url = url;
    config.method = HTTP_METHOD_POST;
    config.cert_pem = supabaseRoot;
    config.timeout_ms = 7000;
    config.disable_auto_redirect = true;
    auto client = esp_http_client_init(&config);
    if (!client) return false;
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "apikey", publishableKey);
    esp_http_client_set_header(client, "x-device-token", deviceToken);
    esp_http_client_set_post_field(client, body, strlen(body));
    const auto err = esp_http_client_perform(client);
    const int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    if (err == ESP_OK && (status == 200 || status == 204)) return true;
    ESP_LOGW(tag, "Supabase HTTP %d (%s), keeping hit %s", status, esp_err_to_name(err), h.id);
    return false;
}

void sender(void*) {
    for (;;) {
        Hit hit{};
        xSemaphoreTake(lock, portMAX_DELAY);
        if (pending.size) hit = pending.hits[pending.head];
        xSemaphoreGive(lock);
        bool sent = false;
        if (hit.id[0] && time(nullptr) > 1704067200 && upload(hit)) {
            xSemaphoreTake(lock, portMAX_DELAY);
            draft = pending;
            --draft.size;
            draft.head = (draft.head+1) % capacity;
            sent = commit(draft);
            xSemaphoreGive(lock);
            if (sent) ESP_LOGI(tag, "Supabase OK: %s", hit.id);
        }
        vTaskDelay(pdMS_TO_TICKS(sent ? 100 : 5000));
    }
}

void onWifi(void*, esp_event_base_t base, int32_t event, void* data) {
    if (base == WIFI_EVENT && event == WIFI_EVENT_STA_DISCONNECTED)
        ESP_LOGW(tag, "Wi-Fi disconnected, reason=%u", unsigned(static_cast<wifi_event_sta_disconnected_t*>(data)->reason));
    if (base == WIFI_EVENT && (event == WIFI_EVENT_STA_START || event == WIFI_EVENT_STA_DISCONNECTED))
        esp_wifi_connect();
    if (base == IP_EVENT && event == IP_EVENT_STA_GOT_IP)
        ESP_LOGI(tag, "Wi-Fi connected; waiting for network time for HTTPS");
}
}

void startResults() {
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(nvs_open("bag_results", NVS_READWRITE, &storage));
    size_t size = sizeof(pending);
    const auto err = nvs_get_blob(storage, "queue_v1", &pending, &size);
    if (err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_ERROR_CHECK(err);
        ESP_ERROR_CHECK(size == sizeof(pending) && pending.head < capacity && pending.size <= capacity
                        ? ESP_OK : ESP_ERR_INVALID_STATE);
    }
    ESP_LOGI(tag, "Pending hits: %u", pending.size);
    lock = xSemaphoreCreateMutex();
    ESP_ERROR_CHECK(lock ? ESP_OK : ESP_ERR_NO_MEM);
    if (!wifiName[0] || !projectUrl[0] || !publishableKey[0] || !deviceToken[0]) {
        ESP_LOGW(tag, "Offline storage only. Run supabase/configure.py and flash again.");
        return;
    }
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t wifi = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wifi));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onWifi, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, onWifi, nullptr));
    wifi_config_t sta{};
    memcpy(sta.sta.ssid, wifiName, strlen(wifiName));
    memcpy(sta.sta.password, wifiPassword, strlen(wifiPassword));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_sntp_config_t clock = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    ESP_ERROR_CHECK(esp_netif_sntp_init(&clock));
    ESP_ERROR_CHECK(xTaskCreate(sender, "bag_upload", 8192, nullptr, 3, nullptr) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}

bool hasResultSpace() {
    xSemaphoreTake(lock, portMAX_DELAY);
    bool space = pending.size < capacity;
    xSemaphoreGive(lock);
    return space;
}

bool saveResult(unsigned long number, const char* uid, float peak, float mass, float duration) {
    xSemaphoreTake(lock, portMAX_DELAY);
    bool saved = false;
    if (pending.size < capacity) {
        draft = pending;
        Hit& h = draft.hits[(draft.head + draft.size++) % capacity];
        uint8_t bytes[16];
        esp_fill_random(bytes, sizeof(bytes));
        bytes[6] = (bytes[6] & 15) | 0x40;
        bytes[8] = (bytes[8] & 63) | 0x80;
        char* p = h.id;
        for (int i = 0; i < 16; ++i) {
            if (i == 4 || i == 6 || i == 8 || i == 10) *p++ = '-';
            p += sprintf(p, "%02x", unsigned(bytes[i]));
        }
        snprintf(h.uid, sizeof(h.uid), "%s", uid);
        h.number = number;
        h.peak = peak;
        h.mass = mass;
        h.duration = duration;
        saved = commit(draft);
        if (saved) ESP_LOGI(tag, "Queued: %s", h.id);
    }
    xSemaphoreGive(lock);
    return saved;
}
