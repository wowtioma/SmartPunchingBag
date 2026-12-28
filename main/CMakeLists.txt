idf_component_register(SRCS "main.cpp" "reader.cpp" "results.cpp" "connection.cpp" INCLUDE_DIRS "."
    EMBED_TXTFILES "gts_root_r4.pem"
    PRIV_REQUIRES esp_driver_i2c esp_timer rc522 nvs_flash esp_wifi esp_netif esp_http_client mbedtls esp_hw_support)
