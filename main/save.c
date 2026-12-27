// Save slots and autosave: one file per slot holding a raw dump of the character struct, in /sd/40c3-citizen-generator when there is an SD card, else in /int/40c3-citizen-generator. Same files as the BadgeVMS app writes in APPS:[40c3_character_generator].
#include <stdio.h>
#include <sys/stat.h>
#include "app.h"
#include "bsp/storage.h"
#include "esp_log.h"

static const char* TAG = "40c3-citizen-generator";

static const char* dir;

static bool usable_dir(const char* path) {
    struct stat st;
    mkdir(path, 0777);
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

const char* save_dir_init(void) {
    // Mounting never formats (format_if_mount_failed = false in the BSP): the launcher owns both.
    if (bsp_storage_mount(BSP_STORAGE_TYPE_SDCARD, "/sd") == ESP_OK && usable_dir("/sd/40c3-citizen-generator")) {
        dir = "/sd/40c3-citizen-generator";
    } else if (bsp_storage_mount(BSP_STORAGE_TYPE_INTERNAL, "/int") == ESP_OK && usable_dir("/int/40c3-citizen-generator")) {
        dir = "/int/40c3-citizen-generator";
    } else {
        ESP_LOGE(TAG, "no SD card or internal storage: saving is off");
        dir = NULL;
    }
    return dir;
}

static bool write_file(const citizen_t* a, const char* file) {
    if (!dir) return false;
    char path[64];
    snprintf(path, sizeof path, "%s/%s", dir, file);
    FILE* f  = fopen(path, "wb");
    bool  ok = f && fwrite(&a->ch, sizeof a->ch, 1, f) == 1;
    if (f) ok = fclose(f) == 0 && ok;
    return ok;
}

static bool read_file(citizen_t* a, const char* file) {
    if (!dir) return false;
    char                path[64];
    citizen_character_t tmp;
    snprintf(path, sizeof path, "%s/%s", dir, file);
    FILE* f  = fopen(path, "rb");
    bool  ok = f && fread(&tmp, sizeof tmp, 1, f) == 1 && tmp.magic == SAVE_MAGIC;
    if (f) fclose(f);
    if (!ok) return false;
    character_sanitize(&tmp);
    a->ch = tmp;
    return true;
}

bool slot_save(const citizen_t* a, int slot) {
    char file[24];
    snprintf(file, sizeof file, "slot%d.bin", slot + 1);
    return write_file(a, file);
}

bool slot_load(citizen_t* a, int slot) {
    char file[24];
    snprintf(file, sizeof file, "slot%d.bin", slot + 1);
    return read_file(a, file);
}

bool autosave_save(const citizen_t* a) {
    return write_file(a, "autosave.bin");
}

bool autosave_load(citizen_t* a) {
    return read_file(a, "autosave.bin");
}
