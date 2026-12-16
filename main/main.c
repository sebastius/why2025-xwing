// X-Wing on the WHY2025 badge: OpenXW (the 1994 DOS game reimplemented) with Aeron on SDL 3, without a GPU.
// The game's CD (your own copy) lives in /sd/xwing/xw94 (game.ins + game.gog of the GOG release, or the CD's
// files), OpenXW's resources in /sd/xwing/resources; settings, pilots and saves are written to /sd/xwing.
//
// SPDX-License-Identifier: MIT
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "aeron_badge.h"
#include "bsp/device.h"
#include "bsp/display.h"
#include "bsp/storage.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_pthread.h"
#include <pthread.h>
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include <SDL3/SDL_log.h>
#include <unistd.h>

static const char *TAG = "xwing";

#define HOME "/sd/xwing"

int xw_main(int argc, char *argv[]);

// The log also goes to /sd/xwing/log.txt: opening the side USB port resets the badge, so the serial log of a
// running game cannot be read afterwards.
static FILE *log_file;
static SemaphoreHandle_t log_lock;

static void log_write(const char *text, size_t len) {
    if (!log_file) return;
    xSemaphoreTake(log_lock, portMAX_DELAY);
    fwrite(text, 1, len, log_file);
    fflush(log_file);
    fsync(fileno(log_file));
    xSemaphoreGive(log_lock);
}

static int log_vprintf(const char *fmt, va_list args) {
    char line[256];
    va_list copy;
    va_copy(copy, args);
    int n = vsnprintf(line, sizeof line, fmt, copy);
    va_end(copy);
    if (n > 0) log_write(line, n < (int)sizeof line ? (size_t)n : sizeof line - 1);
    return vprintf(fmt, args);
}

static void sdl_log(void *userdata, int category, SDL_LogPriority priority, const char *message) {
    (void)userdata;
    (void)category;
    (void)priority;
    printf("SDL: %s\n", message);
    log_write("SDL: ", 5);
    log_write(message, strlen(message));
    log_write("\n", 1);
}

static int tee_write(void *cookie, const char *buf, int len) {
    (void)cookie;
    write(STDERR_FILENO, buf, len);  // the console
    log_write(buf, len);
    return len;
}

static FILE *tee_open(void) {
    FILE *f = funopen(NULL, NULL, tee_write, NULL, NULL);
    if (f) setvbuf(f, NULL, _IOLBF, 256);
    return f;
}

static void log_start(void) {
    log_lock = xSemaphoreCreateMutex();
    log_file = fopen(HOME "/log.txt", "w");
    if (log_file) esp_log_set_vprintf(log_vprintf);
    SDL_SetLogOutputFunction(sdl_log, NULL);
}  // OpenXW's main (src/xw_app/main.c)

static void leave(int code) {
    ESP_LOGI(TAG, "X-Wing exits (%d): back to the launcher", code);
    fflush(stdout);
    bsp_device_restart_to_launcher();
    for (;;) vTaskDelay(portMAX_DELAY);
}

static void show_error(const char *text) {
    ESP_LOGE(TAG, "%s", text);
    AeronBadge_ShowColor(0xA000);  // red; the log tells why
    vTaskDelay(pdMS_TO_TICKS(5000));
    leave(1);
}

static const char *find_cd(void) {
    static const char *const candidates[] = {HOME "/xw94/game.ins", HOME "/xw94/game.cue", HOME "/xw94"};
    struct stat st;
    for (size_t i = 0; i < sizeof candidates / sizeof candidates[0]; i++)
        if (stat(candidates[i], &st) == 0) return candidates[i];
    return NULL;
}

// Internal RAM for the stacks of the game's threads (SDL audio, iMUSE worker): reserved at the start, because the
// game's own allocations use up internal RAM before it starts its music worker. Each pthread_create from the game
// thread frees one block just before ESP-IDF allocates the stack (-Wl,--wrap=pthread_create).
#define STACK_RESERVES 2
#define CHILD_STACK (16 * 1024)
static void *stack_reserve[STACK_RESERVES];

int __real_pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*fn)(void *), void *arg);
int __wrap_pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*fn)(void *), void *arg) {
    if (strcmp(pcTaskGetName(NULL), "xwing") == 0) {
        for (int i = 0; i < STACK_RESERVES; i++) {
            if (stack_reserve[i]) {
                heap_caps_free(stack_reserve[i]);
                stack_reserve[i] = NULL;
                break;
            }
        }
    }
    ESP_LOGI(TAG, "pthread_create from %s: largest internal block %u", pcTaskGetName(NULL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    return __real_pthread_create(thread, attr, fn, arg);
}

static void *game_thread(void *arg) {
    const char *cd = arg;
    char *argv[] = {"xwing", "--xw94-data", (char *)cd, NULL};
    // The threads the game starts (SDL's audio thread, the iMUSE music worker with its OPL3 emulation: most of a
    // core) go to core 1; the game keeps core 0. Their stacks are in internal RAM: the OPL3 emulator and the mixers
    // work on the stack, and through PSRAM (with the game churning the cache) they ran 2.7x slower.
    esp_pthread_cfg_t child = esp_pthread_get_default_config();
    child.stack_size = CHILD_STACK;
    child.stack_alloc_caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    child.pin_to_core = 1;
    child.inherit_cfg = true;
    esp_pthread_set_cfg(&child);
    if (log_file) {
        FILE *tee = tee_open();
        if (tee) {
            stdout = tee;
            stderr = tee;
        }
    }
    leave(xw_main(3, argv));
    return NULL;
}

// Fn + Esc leaves, also while the game is loading.
uint64_t AeronSoft_PresentedFrames(void);

// Diagnosis: where the game thread is (state, saved pc/ra, code addresses on its stack).
static void dump_game_thread(void) {
    TaskHandle_t t = xTaskGetHandle("xwing");
    if (!t) return;
    static const char *const states[] = {"running", "ready", "blocked", "suspended", "deleted", "invalid"};
    eTaskState st = eTaskGetState(t);
    uint32_t *top = *(uint32_t **)t;  // pxTopOfStack, the first field of the TCB
    ESP_LOGW(TAG, "game thread: %s, saved pc %08lx ra %08lx", states[st > 5 ? 5 : st], (unsigned long)top[0],
             (unsigned long)top[1]);
    char line[200];
    int n = 0, found = 0;
    for (int i = 0; i < 2048 && found < 40; i++) {
        uint32_t v = top[i];
        if ((v >= 0x40000000 && v < 0x40400000) || (v >= 0x4ff00000 && v < 0x4ff20000)) {
            n += snprintf(line + n, sizeof line - n, " %08lx", (unsigned long)v);
            found++;
            if (n > 150) {
                ESP_LOGW(TAG, "stack:%s", line);
                n = 0;
            }
        }
    }
    if (n) ESP_LOGW(TAG, "stack:%s", line);
#if CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS
    // CPU time per task since the previous dump
    static TaskStatus_t prev[48];
    static UBaseType_t prev_n;
    TaskStatus_t now[48];
    uint32_t total;
    UBaseType_t cnt = uxTaskGetSystemState(now, 48, &total);
    for (UBaseType_t i = 0; i < cnt; i++) {
        uint32_t before = 0;
        for (UBaseType_t j = 0; j < prev_n; j++)
            if (prev[j].xHandle == now[i].xHandle) before = prev[j].ulRunTimeCounter;
        uint32_t d = now[i].ulRunTimeCounter - before;
        if (d > 100000)
            ESP_LOGW(TAG, "  task %-16s core %d prio %u: %lu ms", now[i].pcTaskName, (int)now[i].xCoreID,
                     (unsigned)now[i].uxCurrentPriority, (unsigned long)(d / 1000));
    }
    memcpy(prev, now, sizeof(TaskStatus_t) * cnt);
    prev_n = cnt;
#endif
}

static void watch_task(void *arg) {
    for (int tick = 0;; tick++) {
        if (tick % 50 == 49)
            ESP_LOGI(TAG, "alive: %llu frames, free %u internal, %u PSRAM", (unsigned long long)AeronSoft_PresentedFrames(),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        static uint64_t last_frames = ~0ull;
        if (tick % 50 == 49) {
            uint64_t f = AeronSoft_PresentedFrames();
            if (f == last_frames || tick % 100 == 99) dump_game_thread();
            last_frames = f;
        }
        if (AeronBadge_QuitRequested()) {
            vTaskDelay(pdMS_TO_TICKS(500));
            leave(0);
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

void app_main(void) {
    esp_err_t res = nvs_flash_init();
    if (res == ESP_ERR_NVS_NO_FREE_PAGES || res == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        // Never erase here: the launcher's settings (WiFi) live in NVS.
        ESP_LOGE(TAG, "NVS: %s", esp_err_to_name(res));
    }
#if CONFIG_PM_ENABLE
    // A game wants the CPU at full speed all the time.
    esp_pm_lock_handle_t pm_lock = NULL;
    if (esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "xwing", &pm_lock) == ESP_OK) esp_pm_lock_acquire(pm_lock);
#endif
    bsp_configuration_t cfg = {.display = {.requested_color_format = BSP_DISPLAY_COLOR_FORMAT_16_565RGB, .num_fbs = 2}};
    if (bsp_device_initialize(&cfg) != ESP_OK || !AeronBadge_Init()) {
        ESP_LOGE(TAG, "no display");
        bsp_device_restart_to_launcher();
    }

    struct stat st;
    if (bsp_storage_mount(BSP_STORAGE_TYPE_SDCARD, "/sd") != ESP_OK || stat("/sd", &st) != 0) {
        show_error("no SD card");
    }
    for (int i = 0; i < STACK_RESERVES; i++)
        stack_reserve[i] = heap_caps_malloc(CHILD_STACK + 256, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    log_start();
    const char *cd = find_cd();
    if (!cd) show_error("no game data: put X-Wing's CD (GOG: game.ins and game.gog) in " HOME "/xw94");
    if (stat(HOME "/resources/config.yaml", &st) != 0) show_error("no OpenXW resources in " HOME "/resources");
    setenv("HOME", HOME, 1);
    setenv("SDL_VIDEO_DRIVER", "dummy", 1);  // the picture goes out through aeron_badge.c
    setenv("SDL_AUDIO_DRIVER", "why2025", 1);
    ESP_LOGI(TAG, "CD: %s; free: %u internal, %u PSRAM", cd,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));

    if (stat(HOME "/oplbench", &st) == 0) {  // diagnosis: the bare OPL3 emulator on this CPU
        extern void XwBench_Opl3(void);
        XwBench_Opl3();
        XwBench_Opl3();
    }
    xTaskCreatePinnedToCore(watch_task, "watch", 8192, NULL, 10, NULL, 1);  // above the music worker

    // A pthread, not a bare FreeRTOS task: SDL asks pthread_self() for its main thread.
    esp_pthread_cfg_t pcfg = esp_pthread_get_default_config();
    pcfg.stack_size = 128 * 1024;
    pcfg.stack_alloc_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    pcfg.prio = 4;
    pcfg.pin_to_core = 0;
    pcfg.thread_name = "xwing";
    esp_pthread_set_cfg(&pcfg);
    pthread_t game;
    if (pthread_create(&game, NULL, game_thread, (void *)cd) != 0) {
        ESP_LOGE(TAG, "no memory for the game's stack");
        bsp_device_restart_to_launcher();
    }
    pthread_detach(game);
}
