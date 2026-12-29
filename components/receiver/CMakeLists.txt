idf_component_register(SRC_DIRS "airplay" "airplay/playfair" "bplist" "video" INCLUDE_DIRS "airplay" "video"
  PRIV_REQUIRES mdns libsodium mbedtls esp_timer esp_hw_support lwip)
# The sender discovers a single receiver through both AirPlay and RAOP.
# Leave on_audio unset. The board drains audio without playing or storing it.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-error -Wno-error=parentheses)
