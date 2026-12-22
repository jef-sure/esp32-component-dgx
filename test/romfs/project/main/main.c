/* Opens the pack of the partition "res" and prints its file hello.txt. */
#include <stdio.h>
#include <stdlib.h>

#include "dgx_romfs.h"
#include "sdkconfig.h"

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
    else printf("res: %s\n", esp_err_to_name(err));
    dgx_romfs_close(&res);
#if CONFIG_IDF_TARGET_LINUX
    fflush(stdout);
    exit(err == ESP_OK ? 0 : 1); /* the scheduler of the computer does not stop when app_main returns */
#endif
}
