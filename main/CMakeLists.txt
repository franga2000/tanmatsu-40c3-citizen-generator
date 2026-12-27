# The part images are built into the app: parts_data.c refers to them by their EMBED_FILES symbols.
file(GLOB PART_PNGS "${CMAKE_CURRENT_LIST_DIR}/../assets/*.png")
idf_component_register(
    SRCS main.c character.c edit.c render.c save.c parts_data.c
    PRIV_REQUIRES badge-bsp esp_timer nvs_flash
    INCLUDE_DIRS "."
    EMBED_FILES ${PART_PNGS})
