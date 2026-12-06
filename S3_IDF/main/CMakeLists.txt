idf_component_register(SRCS "bridge.cpp" INCLUDE_DIRS "." "../../S3_USB_Bridge" REQUIRES esp_wifi esp_netif esp_event esp_timer nvs_flash lwip esp_psram spi_flash)
