idf_component_register(SRCS "main.cpp" "lcd33866.cpp" "../src/Blue.cpp"
    "portal.cpp" "Control.cpp" "Pair.cpp" "../vendor/cJSON.c" "../vendor/qrcodegen.c"
    EMBED_FILES "index.html" "lan.html" "coal.png"
    INCLUDE_DIRS "." "../src" "../vendor"
    PRIV_REQUIRES esp_driver_spi esp_driver_gpio esp_lcd esp_timer esp_partition esp_hw_support
      mbedtls esp_rom esp_wifi esp_netif esp_http_server nvs_flash esp_event lwip bootloader_support)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2)
target_compile_definitions(${COMPONENT_LIB} PRIVATE BLUE_SKU=33866 CJSON_NESTING_LIMIT=4)
