idf_component_register(SRC_DIRS "." INCLUDE_DIRS "."
    REQUIRES eh_agent mbedtls esp_timer esp_hw_support nvs_flash esp_http_server lwip bt esp_driver_jpeg receiver s31_openh264 esp_wifi esp_netif esp_event json
    EMBED_FILES "bench420.bin" "bench718.bin" EMBED_TXTFILES "index.html" "probe.html")
