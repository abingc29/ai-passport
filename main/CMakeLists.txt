idf_component_register(
    SRCS "main.c"
         "passport_quotes.c"
         "passport_logic.c"
         "passport_storage.c"
         "passport_ui.c"
    INCLUDE_DIRS "."
    REQUIRES bsp esp_hw_support esp_timer nvs_flash
)
