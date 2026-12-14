#include <furi.h>
#include <gui/gui.h>
#include <input/input.h>

typedef struct {
    FuriMessageQueue* input_queue;
    ViewPort* view_port;
    Gui* gui;
} RfSurveyStarter;

static void rf_survey_starter_draw_callback(Canvas* canvas, void* ctx) {
    UNUSED(ctx);
    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 12, "RF Survey Starter");
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 2, 30, "Hello, Flipper!");
    canvas_draw_str(canvas, 2, 44, "uFBT build OK");
    canvas_draw_str(canvas, 2, 62, "Press Back to exit");
}

static void rf_survey_starter_input_callback(InputEvent* event, void* ctx) {
    FuriMessageQueue* input_queue = ctx;
    furi_message_queue_put(input_queue, event, FuriWaitForever);
}

int32_t rf_survey_starter_app(void* p) {
    UNUSED(p);

    RfSurveyStarter* app = malloc(sizeof(RfSurveyStarter));
    app->input_queue = furi_message_queue_alloc(8, sizeof(InputEvent));

    app->view_port = view_port_alloc();
    view_port_draw_callback_set(app->view_port, rf_survey_starter_draw_callback, app);
    view_port_input_callback_set(
        app->view_port, rf_survey_starter_input_callback, app->input_queue);

    app->gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(app->gui, app->view_port, GuiLayerFullscreen);

    InputEvent event;
    bool running = true;
    while(running) {
        if(furi_message_queue_get(app->input_queue, &event, FuriWaitForever) == FuriStatusOk) {
            if(event.type == InputTypePress && event.key == InputKeyBack) {
                running = false;
            }
        }
    }

    gui_remove_view_port(app->gui, app->view_port);
    furi_record_close(RECORD_GUI);
    view_port_free(app->view_port);
    furi_message_queue_free(app->input_queue);
    free(app);

    return 0;
}
