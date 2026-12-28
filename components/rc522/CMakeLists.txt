# SPI reader sources from abobija/esp-idf-rc522 v3.0.0 (Apache-2.0).
idf_component_register(SRCS src/rc522.c src/rc522_helpers.c src/rc522_pcd.c
                            src/rc522_picc.c src/rc522_driver.c src/driver/rc522_spi.c
                       INCLUDE_DIRS include PRIV_INCLUDE_DIRS private_include
                       REQUIRES esp_driver_spi esp_driver_gpio esp_event)
