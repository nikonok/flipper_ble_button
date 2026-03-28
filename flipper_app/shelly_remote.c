#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_bt.h>
#include <gui/gui.h>
#include <gui/view_port.h>
#include <input/input.h>
#include <notification/notification_messages.h>

// ---------------------------------------------------------------------------
// BTHome v2 advertisement — impersonates Shelly BLU Button1 (SBBT-002C)
//
// Full payload (21 bytes):
//   02 01 06                    Flags: LE general discoverable
//   06 08 53 42 42 54 2D       Name: "SBBT-"
//   0A 16 D2 FC                Service Data: len=10, type=0x16, UUID=0xFCD2
//   44                         Device info: BTHome v2, event-triggered
//   00 [CTR]                   Object 0x00: packet counter (incremented per press)
//   01 64                      Object 0x01: battery 100%
//   3A [EVT]                   Object 0x3A: button event
//
// Objects must be in ascending ID order: 0x00 < 0x01 < 0x3A  ✓
// ---------------------------------------------------------------------------

#define ADV_CTR_OFFSET 16 // index of counter value byte in adv_payload
#define ADV_EVT_OFFSET 20 // index of button event byte in adv_payload

#define BTHOME_BTN_PRESS 0x01
#define BTHOME_BTN_DOUBLE 0x02
#define BTHOME_BTN_LONG 0x04

// Advertising interval: 1 unit = 0.625ms. 160 = 100ms.
#define ADV_INTERVAL_MIN 160
#define ADV_INTERVAL_MAX 160

// How long to keep advertising per button press.
// Shelly scan cycle is ~500ms; 800ms guarantees at least one reception.
#define BROADCAST_DURATION_MS 800

static uint8_t adv_payload[] = {
    // AD 1: Flags
    0x02, 0x01, 0x06,
    // AD 2: Shortened Local Name "SBBT-"
    0x06, 0x08, 0x53, 0x42, 0x42, 0x54, 0x2D,
    // AD 3: BTHome v2 Service Data
    0x0A, 0x16, 0xD2, 0xFC, // len, type, UUID (little-endian)
    0x44,                   // device info: v2 + event-triggered
    0x00, 0x00,             // packet counter obj ID (0x00) + value (updated at runtime)
    0x01, 0x64,             // battery obj + 100%
    0x3A, 0x01,             // button obj + press
};

// ---------------------------------------------------------------------------
// App state
// ---------------------------------------------------------------------------

typedef struct {
    Gui *gui;
    ViewPort *view_port;
    FuriMessageQueue *event_queue;
    NotificationApp *notifications;
    uint8_t counter;
    bool last_sent;
    bool running;
} App;

// ---------------------------------------------------------------------------
// BLE broadcast
// ---------------------------------------------------------------------------

static void broadcast_button_press(App *app)
{
    // Increment packet counter so HA/Shelly deduplicate correctly
    app->counter++;
    adv_payload[ADV_CTR_OFFSET] = app->counter;
    adv_payload[ADV_EVT_OFFSET] = BTHOME_BTN_PRESS;

    // Use a random-static BLE address derived from the Flipper's hardware UID
    // so HA always recognises this as the same device across sessions.
    // Random-static: top 2 bits of address[5] (MSB) must be 0b11.
    const uint8_t *uid = furi_hal_version_uid();
    GapExtraBeaconConfig config = {
        .min_adv_interval_ms = 100,
        .max_adv_interval_ms = 100,
        .adv_channel_map = GapAdvChannelMapAll,
        .adv_power_level = GapAdvPowerLevel_4dBm,
        .address_type = GapAddressTypeRandom,
        .address = {uid[0], uid[1], uid[2], uid[3], uid[4], (uid[5] & 0x3F) | 0xC0},
    };

    furi_hal_bt_extra_beacon_set_config(&config);
    furi_hal_bt_extra_beacon_set_data(adv_payload, sizeof(adv_payload));
    furi_hal_bt_extra_beacon_start();

    furi_delay_ms(BROADCAST_DURATION_MS);

    furi_hal_bt_extra_beacon_stop();

    // Visual + haptic feedback
    notification_message(app->notifications, &sequence_success);

    app->last_sent = true;
    view_port_update(app->view_port);
}

// ---------------------------------------------------------------------------
// GUI
// ---------------------------------------------------------------------------

static void draw_callback(Canvas *canvas, void *ctx)
{
    App *app = ctx;
    canvas_clear(canvas);

    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 4, AlignCenter, AlignTop, "Shelly Remote");

    canvas_draw_line(canvas, 0, 16, 128, 16);

    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, 64, 24, AlignCenter, AlignTop, "Press OK to send trigger");
    canvas_draw_str_aligned(canvas, 64, 36, AlignCenter, AlignTop, "Back to exit");

    if (app->last_sent) {
        canvas_set_font(canvas, FontPrimary);
        canvas_draw_str_aligned(canvas, 64, 50, AlignCenter, AlignTop, "Sent!");
    }
}

static void input_callback(InputEvent *event, void *ctx)
{
    furi_message_queue_put(ctx, event, FuriWaitForever);
}

// ---------------------------------------------------------------------------
// Entry point
// ---------------------------------------------------------------------------

int32_t shelly_remote_app(void *p)
{
    UNUSED(p);

    App *app = malloc(sizeof(App));
    app->counter = 0;
    app->last_sent = false;
    app->running = true;

    app->event_queue = furi_message_queue_alloc(8, sizeof(InputEvent));
    app->notifications = furi_record_open(RECORD_NOTIFICATION);

    app->view_port = view_port_alloc();
    view_port_draw_callback_set(app->view_port, draw_callback, app);
    view_port_input_callback_set(app->view_port, input_callback, app->event_queue);

    app->gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(app->gui, app->view_port, GuiLayerFullscreen);

    InputEvent event;
    while (app->running) {
        if (furi_message_queue_get(app->event_queue, &event, 100) == FuriStatusOk) {
            if (event.type == InputTypeShort) {
                switch (event.key) {
                case InputKeyOk:
                    app->last_sent = false;
                    view_port_update(app->view_port);
                    broadcast_button_press(app);
                    break;
                case InputKeyBack:
                    app->running = false;
                    break;
                default:
                    break;
                }
            }
        }
    }

    // Cleanup: stop beacon if still running
    if (furi_hal_bt_extra_beacon_is_active()) {
        furi_hal_bt_extra_beacon_stop();
    }

    gui_remove_view_port(app->gui, app->view_port);
    view_port_free(app->view_port);
    furi_record_close(RECORD_GUI);
    furi_record_close(RECORD_NOTIFICATION);
    furi_message_queue_free(app->event_queue);
    free(app);

    return 0;
}
