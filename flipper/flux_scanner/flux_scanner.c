#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <input/input.h>
#include <lib/subghz/devices/devices.h>

// Rabbit Labs Flux Capacitor (EBYTE E07-433M20S) receive range.
#define FLUX_FREQ_START 425000000UL
#define FLUX_FREQ_END 450500000UL
#define FLUX_FREQ_STEP 500000UL
#define FLUX_CHANNELS ((FLUX_FREQ_END - FLUX_FREQ_START) / FLUX_FREQ_STEP + 1) // 52

// Device registry names (public, stable identifiers).
#define FLUX_DEVICE_EXT "cc1101_ext"
#define FLUX_DEVICE_INT "cc1101_int"

// RSSI mapping for the on-screen spectrum (dBm).
#define FLUX_RSSI_FLOOR (-100.0f)
#define FLUX_RSSI_CEIL (-45.0f)
#define FLUX_THRESHOLD_MIN (-100)
#define FLUX_THRESHOLD_MAX (-50)
#define FLUX_PEAK_DECAY (2.0f) // dB per sweep, so bursts linger a moment

typedef struct {
    FuriMutex* mutex;
    FuriThread* worker;
    volatile bool worker_running;
    bool scanning;
    bool radio_connected;
    const char* radio_label; // "EXT" or "INT"
    int threshold; // dBm, active cutoff
    float cur[FLUX_CHANNELS];
    float peak[FLUX_CHANNELS];

    FuriMessageQueue* input_queue;
    ViewPort* view_port;
    Gui* gui;
} FluxScanner;

static uint32_t flux_channel_freq(size_t i) {
    return FLUX_FREQ_START + (uint32_t)i * FLUX_FREQ_STEP;
}

static int flux_rssi_to_height(float rssi, int max_h) {
    if(rssi <= FLUX_RSSI_FLOOR) return 0;
    if(rssi >= FLUX_RSSI_CEIL) return max_h;
    float frac = (rssi - FLUX_RSSI_FLOOR) / (FLUX_RSSI_CEIL - FLUX_RSSI_FLOOR);
    return (int)(frac * max_h);
}

static void flux_format_mhz(uint32_t freq, char* out, size_t out_size) {
    uint32_t mhz = freq / 1000000UL;
    uint32_t khz = (freq % 1000000UL) / 1000UL;
    snprintf(out, out_size, "%lu.%03lu", (unsigned long)mhz, (unsigned long)khz);
}

static void flux_draw_callback(Canvas* canvas, void* ctx) {
    FluxScanner* app = ctx;
    furi_mutex_acquire(app->mutex, FuriWaitForever);

    bool scanning = app->scanning;
    int threshold = app->threshold;
    const char* radio = app->radio_label;
    bool connected = app->radio_connected;

    // Snapshot peaks and find the two strongest active channels.
    float peak[FLUX_CHANNELS];
    memcpy(peak, app->peak, sizeof(peak));
    furi_mutex_release(app->mutex);

    int active_count = 0;
    int best1 = -1, best2 = -1;
    for(size_t i = 0; i < FLUX_CHANNELS; i++) {
        if(peak[i] >= (float)threshold) {
            active_count++;
            if(best1 < 0 || peak[i] > peak[best1]) {
                best2 = best1;
                best1 = (int)i;
            } else if(best2 < 0 || peak[i] > peak[best2]) {
                best2 = (int)i;
            }
        }
    }

    canvas_clear(canvas);

    // Title + radio tag.
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 9, "Flux Scanner");
    char tag[16];
    snprintf(tag, sizeof(tag), "[%s%s]", radio, connected ? "" : "?");
    canvas_draw_str_aligned(canvas, 126, 9, AlignRight, AlignBottom, tag);

    // Status line.
    canvas_set_font(canvas, FontSecondary);
    char status[32];
    snprintf(
        status,
        sizeof(status),
        "%s thr%ddBm act%d",
        scanning ? "RUN" : "STOP",
        threshold,
        active_count);
    canvas_draw_str(canvas, 2, 18, status);

    // Spectrum: baseline at y=50, bars grow upward (max height 30).
    const int baseline = 50;
    const int max_h = 30;
    canvas_draw_line(canvas, 0, baseline, 127, baseline);
    for(size_t i = 0; i < FLUX_CHANNELS; i++) {
        int x = 2 + (int)i * 2;
        int h = flux_rssi_to_height(peak[i], max_h);
        if(h > 0) canvas_draw_line(canvas, x, baseline - h, x, baseline);
        if((int)i == best1 && peak[i] >= (float)threshold) {
            canvas_draw_line(canvas, x, baseline - max_h - 1, x, baseline - max_h - 1);
        }
    }

    // Top active list (up to two entries).
    char line[40];
    char fbuf[12];
    if(best1 >= 0) {
        flux_format_mhz(flux_channel_freq(best1), fbuf, sizeof(fbuf));
        snprintf(line, sizeof(line), "1:%sMHz %ddBm", fbuf, (int)peak[best1]);
        canvas_draw_str(canvas, 2, 59, line);
    } else {
        canvas_draw_str(canvas, 2, 59, scanning ? "scanning..." : "OK=start");
    }
    if(best2 >= 0) {
        flux_format_mhz(flux_channel_freq(best2), fbuf, sizeof(fbuf));
        snprintf(line, sizeof(line), "2:%sMHz %ddBm", fbuf, (int)peak[best2]);
        canvas_draw_str(canvas, 2, 67, line);
    }
}

static void flux_input_callback(InputEvent* event, void* ctx) {
    FluxScanner* app = ctx;
    furi_message_queue_put(app->input_queue, event, FuriWaitForever);
}

static int32_t flux_worker_thread(void* ctx) {
    FluxScanner* app = ctx;

    subghz_devices_init();

    const SubGhzDevice* device = subghz_devices_get_by_name(FLUX_DEVICE_EXT);
    const char* label = "EXT";
    if(device == NULL) {
        device = subghz_devices_get_by_name(FLUX_DEVICE_INT);
        label = "INT";
    }

    bool connected = false;
    if(device != NULL) {
        subghz_devices_begin(device);
        subghz_devices_reset(device);
        connected = subghz_devices_is_connect(device);
        // If the external module is absent, fall back to the internal radio.
        if(!connected && strcmp(label, "EXT") == 0) {
            subghz_devices_end(device);
            device = subghz_devices_get_by_name(FLUX_DEVICE_INT);
            label = "INT";
            if(device != NULL) {
                subghz_devices_begin(device);
                subghz_devices_reset(device);
                connected = subghz_devices_is_connect(device);
            }
        }
        if(device != NULL) {
            subghz_devices_load_preset(device, FuriHalSubGhzPresetOok650Async, NULL);
        }
    }

    furi_mutex_acquire(app->mutex, FuriWaitForever);
    app->radio_label = label;
    app->radio_connected = connected;
    furi_mutex_release(app->mutex);

    while(app->worker_running) {
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        bool scanning = app->scanning;
        furi_mutex_release(app->mutex);

        if(!scanning || device == NULL) {
            if(device != NULL) subghz_devices_idle(device);
            furi_delay_ms(60);
            continue;
        }

        for(size_t i = 0; i < FLUX_CHANNELS && app->worker_running; i++) {
            uint32_t freq = flux_channel_freq(i);
            float rssi = FLUX_RSSI_FLOOR;
            if(subghz_devices_is_frequency_valid(device, freq)) {
                subghz_devices_idle(device);
                subghz_devices_set_frequency(device, freq);
                subghz_devices_set_rx(device);
                furi_delay_ms(3);
                rssi = subghz_devices_get_rssi(device);
            }

            furi_mutex_acquire(app->mutex, FuriWaitForever);
            app->cur[i] = rssi;
            float decayed = app->peak[i] - FLUX_PEAK_DECAY;
            app->peak[i] = (rssi > decayed) ? rssi : decayed;
            furi_mutex_release(app->mutex);
        }

        view_port_update(app->view_port);
    }

    if(device != NULL) {
        subghz_devices_idle(device);
        subghz_devices_sleep(device);
        subghz_devices_end(device);
    }
    subghz_devices_deinit();
    return 0;
}

int32_t flux_scanner_app(void* p) {
    UNUSED(p);

    FluxScanner* app = malloc(sizeof(FluxScanner));
    app->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    app->scanning = false;
    app->radio_connected = false;
    app->radio_label = "INT";
    app->threshold = -90;
    for(size_t i = 0; i < FLUX_CHANNELS; i++) {
        app->cur[i] = FLUX_RSSI_FLOOR;
        app->peak[i] = FLUX_RSSI_FLOOR;
    }
    app->input_queue = furi_message_queue_alloc(8, sizeof(InputEvent));

    app->view_port = view_port_alloc();
    view_port_draw_callback_set(app->view_port, flux_draw_callback, app);
    view_port_input_callback_set(app->view_port, flux_input_callback, app);
    app->gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(app->gui, app->view_port, GuiLayerFullscreen);

    app->worker_running = true;
    app->worker = furi_thread_alloc_ex("FluxScannerWorker", 2048, flux_worker_thread, app);
    furi_thread_start(app->worker);

    InputEvent event;
    bool running = true;
    while(running) {
        if(furi_message_queue_get(app->input_queue, &event, FuriWaitForever) == FuriStatusOk) {
            if(event.type != InputTypePress && event.type != InputTypeRepeat) continue;
            switch(event.key) {
            case InputKeyOk:
                furi_mutex_acquire(app->mutex, FuriWaitForever);
                app->scanning = !app->scanning;
                furi_mutex_release(app->mutex);
                view_port_update(app->view_port);
                break;
            case InputKeyUp:
                furi_mutex_acquire(app->mutex, FuriWaitForever);
                if(app->threshold < FLUX_THRESHOLD_MAX) app->threshold += 5;
                furi_mutex_release(app->mutex);
                view_port_update(app->view_port);
                break;
            case InputKeyDown:
                furi_mutex_acquire(app->mutex, FuriWaitForever);
                if(app->threshold > FLUX_THRESHOLD_MIN) app->threshold -= 5;
                furi_mutex_release(app->mutex);
                view_port_update(app->view_port);
                break;
            case InputKeyBack:
                running = false;
                break;
            default:
                break;
            }
        }
    }

    app->worker_running = false;
    furi_thread_join(app->worker);
    furi_thread_free(app->worker);

    gui_remove_view_port(app->gui, app->view_port);
    furi_record_close(RECORD_GUI);
    view_port_free(app->view_port);
    furi_message_queue_free(app->input_queue);
    furi_mutex_free(app->mutex);
    free(app);

    return 0;
}
