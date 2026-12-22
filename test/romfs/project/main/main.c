/* Opens the pack of the partition "res", prints its file hello.txt and the sizes of the files of the needs that went
 * into it, by the paths dgx_assets.h has for them. */
#include <stdio.h>
#include <stdlib.h>

#include "dgx_romfs.h"
#include "sdkconfig.h"
#if __has_include("dgx_assets.h")
#include "dgx_assets.h" /* there if the build has needs */
#endif

#if defined(DGX_ROMFS_hand) || defined(DGX_ROMFS_icon) || defined(DGX_ROMFS_script)
static esp_err_t size_of(const dgx_romfs_t *fs, const char *path)
{
    dgx_romfs_file_t file;
    esp_err_t        err = dgx_romfs_find(fs, path, &file);
    if (err == ESP_OK) printf("res/%s: %u bytes\n", path, (unsigned)file.size);
    return err;
}
#endif

void app_main(void)
{
    dgx_romfs_t      res;
    dgx_romfs_file_t file;
    char             text[64];
    size_t           n   = 0;
    esp_err_t        err = dgx_romfs_open_partition("res", &res);
    if (err == ESP_OK) err = dgx_romfs_find(&res, "hello.txt", &file);
    if (err == ESP_OK) {
        n   = file.size < sizeof(text) - 1 ? file.size : sizeof(text) - 1;
        err = dgx_romfs_read(&res, &file, 0, text, n);
    }
    text[n] = 0;
    if (err == ESP_OK) printf("res/hello.txt: %s", text);
#ifdef DGX_ROMFS_hand
    if (err == ESP_OK) err = size_of(&res, DGX_ROMFS_hand);
#endif
#ifdef DGX_ROMFS_icon
    if (err == ESP_OK) err = size_of(&res, DGX_ROMFS_icon);
#endif
#ifdef DGX_ROMFS_script
    if (err == ESP_OK) err = size_of(&res, DGX_ROMFS_script);
#endif
    if (err != ESP_OK) printf("res: %s\n", esp_err_to_name(err));
    dgx_romfs_close(&res);
#if CONFIG_IDF_TARGET_LINUX
    fflush(stdout);
    exit(err == ESP_OK ? 0 : 1); /* the scheduler of the computer does not stop when app_main returns */
#endif
}
