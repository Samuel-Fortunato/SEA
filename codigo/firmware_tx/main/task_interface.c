#include <stdio.h>
#include <string.h>
#include "tx_runtime.h"
#include "lcd.h"
#include "esp_timer.h"
#include "esp_log.h"

typedef enum {
    HOME, MAIN_MENU, MODE_MENU, TX_MENU, DEADZONE_MENU, INVERT_MENU, IMU_MENU,
    RX_MENU, SERVO_MENU, SERVO_FIELDS, CURVE_MENU, CURVE_FIELDS,
    MIX_SERVO_MENU, MIX_CHANNEL_MENU, MIX_PRESET_MENU
} screen_t;

typedef enum {
    NAVIGATION, EDIT_VALUE, STICK_CENTER, STICK_RANGE, IMU_ZERO,
    CONFIRM_EXIT, WAIT_GET, WAIT_SET, WAIT_RECONCILE, MESSAGE, SAVED
} modal_t;

typedef enum { SCOPE_NONE, SCOPE_TX, SCOPE_RX } scope_t;
typedef enum {
    FIELD_DEADZONE, FIELD_AXIS_INVERT, FIELD_IMU_MAX,
    FIELD_SERVO_MIN, FIELD_SERVO_CENTER, FIELD_SERVO_MAX, FIELD_SERVO_INVERT,
    FIELD_CURVE_TYPE, FIELD_CURVE_INTENSITY, FIELD_MIX
} field_t;

typedef struct {
    screen_t screen;
    unsigned selected;
} menu_t;

typedef struct {
    field_t field;
    int value, min, max;
    unsigned step;
    int steps[3];
    const char *label;
} editor_t;

typedef struct {
    menu_t menus[5]; // Home -> Main -> RX -> servo/channel -> fields
    unsigned depth;
    modal_t modal;
    scope_t scope;
    bool dirty, exit_home;
    unsigned exit_selected;
    int64_t saved_until_us;
    tx_settings_t tx;
    rx_settings_t rx;
    tx_settings_t calibration;
    unsigned servo, channel;
    editor_t edit;
    const char *message;
    char displayed[4][21];
} interface_t;

static const char *const main_items[] = {"Control mode", "TX settings", "RX settings"};
static const char *const tx_items[] = {
    "Calibrate sticks", "Joystick deadzone", "Joystick inversion", "Zero IMU", "IMU max angle"
};
static const char *const rx_items[] = {"Mixing presets", "Manual mixing", "Servo settings", "Curves"};
static const char *const mix_preset_items[] = {
    "One to one", "Sum / cancel", "Flaperons", "Elevons", "Flaps / Gear"
};

// Presets alteram apenas a matriz de mixing, preservando a configuração dos servos e curvas.
static const int16_t mix_presets[][SERVO_COUNT][CH_COUNT] = {
    {
        [0] = {[CH_ROLL] = MIX_SCALE},
        [1] = {[CH_PITCH] = MIX_SCALE},
        [2] = {[CH_YAW] = MIX_SCALE},
        [3] = {[CH_AUX] = MIX_SCALE},
    },
    {
        [0] = {[CH_ROLL] = MIX_SCALE / 2, [CH_YAW] = MIX_SCALE / 2},
        [1] = {[CH_PITCH] = MIX_SCALE / 2, [CH_AUX] = MIX_SCALE / 2},
        [2] = {[CH_YAW] = MIX_SCALE / 2},
        [3] = {[CH_AUX] = MIX_SCALE / 2},
    },
    {
        [0] = {[CH_ROLL] = MIX_SCALE, [CH_FLAPS] = 3 * MIX_SCALE / 10},
        [1] = {[CH_ROLL] = -MIX_SCALE, [CH_FLAPS] = 3 * MIX_SCALE / 10},
        [2] = {[CH_PITCH] = MIX_SCALE},
        [3] = {[CH_YAW] = MIX_SCALE},
    },
    {
        [0] = {[CH_ROLL] = MIX_SCALE / 2, [CH_PITCH] = MIX_SCALE / 2},
        [1] = {[CH_ROLL] = -MIX_SCALE / 2, [CH_PITCH] = MIX_SCALE / 2},
        [2] = {[CH_AUX] = MIX_SCALE},
        [3] = {[CH_YAW] = MIX_SCALE},
    },
    {
        [1] = {[CH_FLAPS] = MIX_SCALE / 2},
        [3] = {[CH_GEAR] = MIX_SCALE},
    },
};
static_assert(sizeof(mix_presets) / sizeof(mix_presets[0]) ==
              sizeof(mix_preset_items) / sizeof(mix_preset_items[0]));
static const char *const modes[] = {"Joystick", "IMU"};
static const char *const axes[] = {"J1 X (Roll)", "J1 Y (Pitch)", "J2 X (Yaw)", "J2 Y (AUX)"};
static const char *const imu_axes[] = {"Roll", "Pitch"};
static const char *const servos[] = {
    "S1 Left wing", "S2 Right wing", "S3 Elevator/AUX", "S4 Rudder"
};
static const char *const channels[] = {"Roll", "Pitch", "Yaw", "AUX", "Flaps", "Gear"};
static const char *const servo_fields[] = {"Min", "Center", "Max", "Inverted"};
static const char *const curve_fields[] = {"Type", "Intensity"};
static const char *const curve_types[] = {"Linear", "Exponential", "Sigmoid"};

static tx_state_t read_state(tx_context_t *ctx)
{
    tx_state_t state;
    xSemaphoreTake(ctx->state_mutex, portMAX_DELAY);
    state = ctx->state;
    xSemaphoreGive(ctx->state_mutex);
    return state;
}

static menu_t *current(interface_t *ui)
{
    return &ui->menus[ui->depth];
}

static void enter(interface_t *ui, screen_t screen)
{
    ui->menus[++ui->depth] = (menu_t){.screen = screen};
}

static void message(interface_t *ui, const char *text)
{
    ui->modal = MESSAGE;
    ui->message = text;
}

// Mostrar sucesso brevemente, sem bloquear a task ou exigir outro OK.
static void saved(interface_t *ui, const char *text)
{
    ui->modal = SAVED;
    ui->message = text;
    ui->saved_until_us = esp_timer_get_time() + UI_SAVED_MS * 1000;
}

static void leave_scope(interface_t *ui)
{
    ui->depth = ui->exit_home ? 0 : 1;
    ui->scope = SCOPE_NONE;
    ui->dirty = false;
    ui->modal = NAVIGATION;
}

static void request_exit(interface_t *ui, bool home)
{
    ui->exit_home = home;
    if (ui->dirty) {
        ui->exit_selected = 2; // Keep editing: não guardar nem descartar por acidente.
        ui->modal = CONFIRM_EXIT;
    } else {
        leave_scope(ui);
    }
}

/** Envia o pedido sem bloquear a interface. O resultado chega noutra queue. */
static bool request_remote(tx_context_t *ctx, interface_t *ui, remote_request_type_t type)
{
    remote_request_t request = {.type = type};
    if (type == REMOTE_CONFIG_SET)
        request.config = ui->rx;

    return ctx->transmission_task &&
        xQueueSend(ctx->remote_request_queue, &request, 0) == pdTRUE;
}

static void save_scope(tx_context_t *ctx, interface_t *ui)
{
    if (ui->scope == SCOPE_TX) {
        if (!tx_settings_valid(&ui->tx)) {
            message(ui, "Invalid TX settings");
            return;
        }
        if (tx_settings_save(&ui->tx) != ESP_OK) {
            message(ui, "Save failed");
            return;
        }

        xSemaphoreTake(ctx->state_mutex, portMAX_DELAY);
        ctx->state.config = ui->tx;
        xSemaphoreGive(ctx->state_mutex);
        leave_scope(ui);
        saved(ui, "TX saved");
    } else {
        if (request_remote(ctx, ui, REMOTE_CONFIG_SET))
            ui->modal = WAIT_SET;
        else
            message(ui, "Radio unavailable");
    }
}

static void process_result(tx_context_t *ctx, interface_t *ui)
{
    if (ui->modal == SAVED && esp_timer_get_time() >= ui->saved_until_us)
        ui->modal = NAVIGATION;
    if (ui->modal != WAIT_GET && ui->modal != WAIT_SET && ui->modal != WAIT_RECONCILE)
        return;

    remote_result_t result;
    if (xQueueReceive(ctx->remote_result_queue, &result, 0) != pdTRUE)
        return;

    if (ui->modal == WAIT_SET) {
        if (result.status == REMOTE_OK && result.type == REMOTE_CONFIG_SET) {
            leave_scope(ui);
            saved(ui, "RX saved");
        } else if (result.status == REMOTE_ERR_INVALID) {
            message(ui, "RX rejected config");
        } else if (result.status == REMOTE_ERR_STORAGE) {
            message(ui, "RX storage error");
        } else {
            // Um SET sem confirmação pode ter sido aplicado: nunca reutilizar a cópia antiga.
            ui->dirty = false;
            if (request_remote(ctx, ui, REMOTE_CONFIG_GET))
                ui->modal = WAIT_RECONCILE;
            else {
                leave_scope(ui);
                message(ui, "RX state unknown");
            }
        }
        return;
    }

    bool reconcile = ui->modal == WAIT_RECONCILE;
    if (result.type == REMOTE_CONFIG_GET && result.status == REMOTE_OK) {
        ui->rx = result.config;
        ui->dirty = false;
        ui->modal = NAVIGATION;
        if (reconcile) {
            ui->depth = 2; // Voltar à raiz RX com a configuração efetivamente ativa.
            message(ui, "RX state reloaded");
        }
    } else {
        leave_scope(ui);
        message(ui, reconcile ? "RX state unknown" : "RX not responding");
    }
}

static bool recent_sticks(tx_context_t *ctx, joystick_sample_t *sample)
{
    return xQueuePeek(ctx->adc_queue, sample, 0) == pdTRUE &&
        esp_timer_get_time() - sample->timestamp_us <= TX_INPUT_MAX_AGE_MS * 1000;
}

static bool recent_imu(tx_context_t *ctx, imu_sample_t *sample)
{
    return xQueuePeek(ctx->imu_queue, sample, 0) == pdTRUE &&
        esp_timer_get_time() - sample->timestamp_us <= TX_INPUT_MAX_AGE_MS * 1000;
}

static bool capture_ranges(tx_context_t *ctx, interface_t *ui)
{
    joystick_sample_t sample;
    if (!recent_sticks(ctx, &sample))
        return false;
    for (unsigned i = 0; i < JOYSTICK_AXIS_COUNT; i++) {
        tx_joystick_axis_config_t *axis = &ui->calibration.axes[i];
        if (sample.filtered[i] < axis->min)
            axis->min = sample.filtered[i];
        if (sample.filtered[i] > axis->max)
            axis->max = sample.filtered[i];
    }
    return true;
}

/** Todos os valores usam inteiros; os passos correspondem às unidades internas. */
static void begin_edit(interface_t *ui, field_t field)
{
    editor_t editor = {.field = field};
    tx_joystick_axis_config_t *axis = &ui->tx.axes[ui->channel % JOYSTICK_AXIS_COUNT];
    servo_config_t *servo = &ui->rx.servos[ui->servo];
    switch (field) {
    case FIELD_DEADZONE:
        editor.steps[0] = 1; editor.steps[1] = 10; editor.steps[2] = 25;
        editor.step = 1;
        editor.label = "Deadzone";
        editor.value = axis->dead_zone;
        editor.max = axis->center - axis->min - 1;
        if (axis->max - axis->center - 1 < editor.max)
            editor.max = axis->max - axis->center - 1;
        if (editor.max > 500) editor.max = 500;
        break;
    case FIELD_AXIS_INVERT:
        editor.steps[0] = editor.steps[1] = editor.steps[2] = 1;
        editor.step = 0;
        editor.label = "Axis inversion";
        editor.value = axis->inverted;
        editor.max = 1;
        break;
    case FIELD_IMU_MAX:
        editor.label = "IMU max angle";
        editor.value = ui->tx.imu[ui->channel].max_angle_cdeg;
        editor.min = 100; editor.max = 9000;
        editor.steps[0] = 100; editor.steps[1] = 500; editor.steps[2] = 1000;
        editor.step = 0;
        break;
    case FIELD_SERVO_MIN:
    case FIELD_SERVO_CENTER:
    case FIELD_SERVO_MAX:
        // Intervalo de edição inicial, NÃO um limite mecânico validado.
        // O RX valida os limites físicos de cada servo antes de aplicar.
        editor.steps[0] = 1; editor.steps[1] = 10; editor.steps[2] = 100;
        editor.step = 1;
        editor.min = 500; editor.max = 2500;
        if (field == FIELD_SERVO_MIN) {
            editor.label = "Min PWM"; editor.value = servo->min_us;
            if (servo->center_us - 1 < editor.max) editor.max = servo->center_us - 1;
        } else if (field == FIELD_SERVO_CENTER) {
            editor.label = "Center PWM"; editor.value = servo->center_us;
            if (servo->min_us + 1 > editor.min) editor.min = servo->min_us + 1;
            if (servo->max_us - 1 < editor.max) editor.max = servo->max_us - 1;
        } else {
            editor.label = "Max PWM"; editor.value = servo->max_us;
            if (servo->center_us + 1 > editor.min) editor.min = servo->center_us + 1;
        }
        break;
    case FIELD_SERVO_INVERT:
        editor.steps[0] = editor.steps[1] = editor.steps[2] = 1;
        editor.step = 0;
        editor.label = "Servo inversion"; editor.value = servo->inverted; editor.max = 1;
        break;
    case FIELD_CURVE_TYPE:
        editor.steps[0] = editor.steps[1] = editor.steps[2] = 1;
        editor.step = 0;
        editor.label = "Curve type"; editor.value = ui->rx.curves[ui->channel].type; editor.max = 2;
        break;
    case FIELD_CURVE_INTENSITY:
        editor.label = "Curve intensity"; editor.value = ui->rx.curves[ui->channel].intensity;
        editor.max = 100;
        editor.steps[0] = 1; editor.steps[1] = 5; editor.steps[2] = 10;
        editor.step = 1;
        break;
    case FIELD_MIX:
        editor.label = "Mixing"; editor.value = ui->rx.mixing[ui->servo][ui->channel];
        editor.min = -MIX_SCALE; editor.max = MIX_SCALE;
        editor.steps[0] = MIX_SCALE / 100; editor.steps[1] = MIX_SCALE / 10;
        editor.steps[2] = MIX_SCALE / 4;
        editor.step = 1;
        break;
    }
    if (editor.max < editor.min) {
        message(ui, "Invalid limits");
        return;
    }
    ui->edit = editor;
    ui->modal = EDIT_VALUE;
}

static void accept_edit(interface_t *ui)
{
    editor_t *e = &ui->edit;
    int v = e->value;
    if (v < e->min || v > e->max) {
        message(ui, "Value out of range");
        return;
    }

    // Comparar o valor antes de o alterar para não marcar edições sem efeito.
    int old = v;
    switch (e->field) {
    case FIELD_DEADZONE:
        old = ui->tx.axes[ui->channel].dead_zone;
        ui->tx.axes[ui->channel].dead_zone = v; break;
    case FIELD_AXIS_INVERT:
        old = ui->tx.axes[ui->channel].inverted;
        ui->tx.axes[ui->channel].inverted = v; break;
    case FIELD_IMU_MAX:
        old = ui->tx.imu[ui->channel].max_angle_cdeg;
        ui->tx.imu[ui->channel].max_angle_cdeg = v; break;
    case FIELD_SERVO_MIN:
        old = ui->rx.servos[ui->servo].min_us;
        ui->rx.servos[ui->servo].min_us = v; break;
    case FIELD_SERVO_CENTER:
        old = ui->rx.servos[ui->servo].center_us;
        ui->rx.servos[ui->servo].center_us = v; break;
    case FIELD_SERVO_MAX:
        old = ui->rx.servos[ui->servo].max_us;
        ui->rx.servos[ui->servo].max_us = v; break;
    case FIELD_SERVO_INVERT:
        old = ui->rx.servos[ui->servo].inverted;
        ui->rx.servos[ui->servo].inverted = v; break;
    case FIELD_CURVE_TYPE:
        old = ui->rx.curves[ui->channel].type;
        ui->rx.curves[ui->channel].type = v; break;
    case FIELD_CURVE_INTENSITY:
        old = ui->rx.curves[ui->channel].intensity;
        ui->rx.curves[ui->channel].intensity = v; break;
    case FIELD_MIX:
        old = ui->rx.mixing[ui->servo][ui->channel];
        ui->rx.mixing[ui->servo][ui->channel] = v; break;
    }
    ui->dirty |= old != v;
    ui->modal = NAVIGATION;
}

static unsigned menu_count(screen_t screen)
{
    switch (screen) {
    case MAIN_MENU: return 3;
    case RX_MENU: return 4;
    case MIX_PRESET_MENU: return sizeof(mix_preset_items) / sizeof(mix_preset_items[0]);
    case MODE_MENU: case IMU_MENU: case CURVE_FIELDS: return 2;
    case TX_MENU: return 5;
    case DEADZONE_MENU: case INVERT_MENU: case SERVO_MENU:
    case SERVO_FIELDS: case MIX_SERVO_MENU: return 4;
    case CURVE_MENU: case MIX_CHANNEL_MENU: return CH_COUNT;
    default: return 1;
    }
}

static void select_menu(tx_context_t *ctx, interface_t *ui)
{
    menu_t menu = *current(ui);
    unsigned i = menu.selected;
    switch (menu.screen) {
    case MAIN_MENU:
        ui->dirty = false;
        if (i == 2) {
            ui->scope = SCOPE_RX;
            enter(ui, RX_MENU);
            ui->exit_home = false;
            if (request_remote(ctx, ui, REMOTE_CONFIG_GET))
                ui->modal = WAIT_GET;
            else {
                leave_scope(ui);
                message(ui, "Radio unavailable");
            }
        } else {
            ui->scope = SCOPE_TX;
            ui->tx = read_state(ctx).config;
            enter(ui, i == 0 ? MODE_MENU : TX_MENU);
            if (i == 0)
                current(ui)->selected = ui->tx.mode == MODE_IMU;
        }
        break;
    case MODE_MENU: {
        control_mode_t mode = i ? MODE_IMU : MODE_JOYSTICK;
        ui->dirty |= mode != ui->tx.mode;
        ui->tx.mode = mode;
        request_exit(ui, false);
        break;
    }
    case TX_MENU:
        switch (i) {
        case 0: ui->calibration = ui->tx; ui->modal = STICK_CENTER; break;
        case 1: enter(ui, DEADZONE_MENU); break;
        case 2: enter(ui, INVERT_MENU); break;
        case 3: ui->modal = IMU_ZERO; break;
        case 4: enter(ui, IMU_MENU); break;
        }
        break;
    case DEADZONE_MENU: case INVERT_MENU: case IMU_MENU:
        ui->channel = i;
        begin_edit(ui, menu.screen == DEADZONE_MENU ? FIELD_DEADZONE :
                       menu.screen == INVERT_MENU ? FIELD_AXIS_INVERT : FIELD_IMU_MAX);
        break;
    case RX_MENU:
        enter(ui, i == 0 ? MIX_PRESET_MENU : i == 1 ? MIX_SERVO_MENU :
                  i == 2 ? SERVO_MENU : CURVE_MENU);
        break;
    case MIX_PRESET_MENU:
        ui->dirty |= memcmp(ui->rx.mixing, mix_presets[i], sizeof(ui->rx.mixing)) != 0;
        memcpy(ui->rx.mixing, mix_presets[i], sizeof(ui->rx.mixing));
        request_exit(ui, true);
        break;
    case SERVO_MENU: case MIX_SERVO_MENU:
        ui->servo = i;
        enter(ui, menu.screen == SERVO_MENU ? SERVO_FIELDS : MIX_CHANNEL_MENU);
        break;
    case SERVO_FIELDS:
        begin_edit(ui, (field_t)(FIELD_SERVO_MIN + i));
        break;
    case CURVE_MENU:
        ui->channel = i;
        enter(ui, CURVE_FIELDS);
        break;
    case CURVE_FIELDS:
        begin_edit(ui, i == 0 ? FIELD_CURVE_TYPE : FIELD_CURVE_INTENSITY);
        break;
    case MIX_CHANNEL_MENU:
        ui->channel = i;
        begin_edit(ui, FIELD_MIX);
        break;
    default: break;
    }
}

static void handle_button(tx_context_t *ctx, interface_t *ui, button_id_t button)
{
    switch (ui->modal) {
    case WAIT_GET: case WAIT_SET: case WAIT_RECONCILE:
        return; // Só um pedido remoto em curso.
    case SAVED:
        // A confirmação já saiu da edição; não acionar Flaps/Gear por engano.
        if (button == BTN_GEAR) {
            ui->depth = 0;
            ui->modal = NAVIGATION;
        } else if (button == BTN_OK || button == BTN_FLAPS)
            ui->modal = NAVIGATION;
        return;
    case MESSAGE:
        if (button == BTN_OK || button == BTN_FLAPS)
            ui->modal = NAVIGATION;
        else if (button == BTN_GEAR) {
            if (ui->scope != SCOPE_NONE)
                request_exit(ui, true);
            else {
                ui->depth = 0;
                ui->modal = NAVIGATION;
            }
        }
        return;
    case CONFIRM_EXIT:
        switch (button) {
        case BTN_UP: ui->exit_selected = (ui->exit_selected + 2) % 3; break;
        case BTN_DOWN: ui->exit_selected = (ui->exit_selected + 1) % 3; break;
        case BTN_FLAPS: ui->modal = NAVIGATION; break;
        case BTN_OK:
            if (ui->exit_selected == 0) save_scope(ctx, ui);
            else if (ui->exit_selected == 1) leave_scope(ui);
            else ui->modal = NAVIGATION;
            break;
        default: break;
        }
        return;
    case EDIT_VALUE:
        if (button == BTN_FLAPS) ui->modal = NAVIGATION;
        else if (button == BTN_GEAR && ui->edit.steps[0] != ui->edit.steps[1])
            ui->edit.step = (ui->edit.step + 1) % 3;
        else if (button == BTN_OK) accept_edit(ui);
        else if (button == BTN_UP || button == BTN_DOWN) {
            editor_t *e = &ui->edit;
            int value = e->value + (button == BTN_UP ? 1 : -1) * e->steps[e->step];
            e->value = value < e->min ? e->min : value > e->max ? e->max : value;
        }
        return;
    case STICK_CENTER: case STICK_RANGE: case IMU_ZERO:
        if (button == BTN_FLAPS) {
            ui->modal = NAVIGATION;
        } else if (button == BTN_OK) {
            if (ui->modal == STICK_CENTER) {
                joystick_sample_t sample;
                if (!recent_sticks(ctx, &sample)) return;
                for (unsigned i = 0; i < JOYSTICK_AXIS_COUNT; i++)
                    ui->calibration.axes[i].min = ui->calibration.axes[i].center =
                        ui->calibration.axes[i].max = sample.filtered[i];
                ui->modal = STICK_RANGE;
            } else if (ui->modal == STICK_RANGE) {
                if (!capture_ranges(ctx, ui)) return;
                if (!tx_settings_valid(&ui->calibration)) return;
                ui->tx = ui->calibration;
                ui->dirty = true;
                ui->modal = NAVIGATION;
            } else {
                imu_sample_t sample;
                if (!recent_imu(ctx, &sample)) return;
                ui->tx.imu[0].offset_cdeg = sample.roll_cdeg;
                ui->tx.imu[1].offset_cdeg = sample.pitch_cdeg;
                ui->dirty = true;
                ui->modal = NAVIGATION;
            }
        }
        return;
    case NAVIGATION: break;
    }

    menu_t *menu = current(ui);
    if (menu->screen == HOME) {
        if (button == BTN_OK) enter(ui, MAIN_MENU);
        else if (button == BTN_FLAPS || button == BTN_GEAR) {
            xSemaphoreTake(ctx->state_mutex, portMAX_DELAY);
            if (button == BTN_FLAPS) ctx->state.flaps = !ctx->state.flaps;
            else ctx->state.gear = !ctx->state.gear;
            xSemaphoreGive(ctx->state_mutex);
        }
        return;
    }

    unsigned count = menu_count(menu->screen);
    switch (button) {
    case BTN_UP: menu->selected = (menu->selected + count - 1) % count; break;
    case BTN_DOWN: menu->selected = (menu->selected + 1) % count; break;
    case BTN_OK: select_menu(ctx, ui); break;
    case BTN_FLAPS:
        if (ui->scope != SCOPE_NONE && ui->depth == 2) request_exit(ui, false);
        else ui->depth--;
        break;
    case BTN_GEAR:
        if (ui->scope != SCOPE_NONE) request_exit(ui, true);
        else ui->depth = 0;
        break;
    default: break;
    }
}

static void percent(char out[5], control_value_t value, bool valid)
{
    if (valid) snprintf(out, 5, "%+d", (int)((int32_t)value * 100 / CONTROL_MAX));
    else strcpy(out, "--");
}

// Cinco zonas de quatro caracteres, alinhadas com os botões sob o LCD.
static void soft_keys(char line[21], const char *left, const char *down,
                      const char *ok, const char *up, const char *right)
{
    const char *labels[] = {left, down, ok, up, right};
    memset(line, ' ', 20);
    line[20] = '\0';
    for (unsigned i = 0; i < 5; i++) {
        // Limitar a legenda à largura da zona antes de calcular o alinhamento.
        size_t length = strnlen(labels[i], 4);
        memcpy(line + 4 * i + (4 - length) / 2, labels[i], length);
    }
}

static void render_home(tx_context_t *ctx, char lines[4][21])
{
    tx_state_t state = read_state(ctx);
    tx_diagnostics_t diag;
    taskENTER_CRITICAL(&ctx->diagnostics_lock);
    diag = ctx->diagnostics;
    taskEXIT_CRITICAL(&ctx->diagnostics_lock);
    bool linked = diag.control_sent &&
        esp_timer_get_time() - diag.last_control_us <= FAILSAFE_TIMEOUT_MS * 1000;
    joystick_sample_t adc = {0};
    imu_sample_t imu = {0};
    bool adc_ok = recent_sticks(ctx, &adc);
    bool use_imu = state.config.mode == MODE_IMU;
    bool imu_ok = recent_imu(ctx, &imu);
    bool rp_ok = use_imu ? imu_ok : adc_ok;
    linked = linked && adc_ok && (!use_imu || imu_ok);
    char r[5], p[5], y[5], a[5];
    percent(r, use_imu ? imu.roll : adc.normalized[0], rp_ok);
    percent(p, use_imu ? imu.pitch : adc.normalized[1], rp_ok);
    percent(y, adc.normalized[2], adc_ok);
    percent(a, adc.normalized[3], adc_ok);
    const char *fault = !imu_ok && !adc_ok ? "I!A!" : !imu_ok ? "IMU!" : !adc_ok ? "ADC!" : "";
    snprintf(lines[0], 21, "%-8s %-4s L:%s", use_imu ? "IMU" : "Joystick", fault, linked ? "OK" : "--");
    snprintf(lines[1], 21, "Roll %4s%% Yaw %4s%%", r, y);
    snprintf(lines[2], 21, "Pitch%4s%% AUX %4s%%", p, a);
    snprintf(lines[3], 21, "F:%-3s   Menu   G:%3s", state.flaps ? "ON" : "OFF", state.gear ? "ON" : "OFF");
}

static void format_mix(char *out, size_t size, int value)
{
    int tenths = value * 1000 / MIX_SCALE;
    int magnitude = tenths < 0 ? -tenths : tenths;
    if (magnitude % 10)
        snprintf(out, size, "%s%d.%d%%", tenths < 0 ? "-" : "", magnitude / 10, magnitude % 10);
    else
        snprintf(out, size, "%d%%", tenths / 10);
}

// Pré-visualização da dead zone em edição, sem alterar a configuração ativa.
static void render_deadzone(tx_context_t *ctx, interface_t *ui, char lines[4][21])
{
    const editor_t *e = &ui->edit;
    const tx_joystick_axis_config_t *axis = &ui->tx.axes[ui->channel];
    char title[48];
    snprintf(title, sizeof(title), "J%u%c DZ:%u Step:%u", ui->channel / 2 + 1,
             ui->channel % 2 ? 'Y' : 'X', (unsigned)e->value,
             (unsigned)e->steps[e->step]);
    snprintf(lines[0], 21, "%.20s", title);

    joystick_sample_t sample;
    if (!recent_sticks(ctx, &sample)) {
        strcpy(lines[1], "No fresh sample");
        return;
    }

    int delta = (int)sample.filtered[ui->channel] - axis->center;
    bool inside = delta >= -e->value && delta <= e->value;
    snprintf(lines[1], 21, "Delta:%+d ADC %s", delta, inside ? "IN" : "OUT");

    // Zoom central: -100 a +100 ADC em 19 posições; '=' marca a dead zone.
    for (int i = 0; i < 19; i++) {
        int position = (i - 9) * 100 / 9;
        lines[2][i] = position >= -e->value && position <= e->value ? '=' : '-';
    }
    lines[2][9] = '|';
    int clamped = delta < -100 ? -100 : delta > 100 ? 100 : delta;
    lines[2][((clamped + 100) * 18 + 100) / 200] = '*';
    lines[2][19] = '\0';
}

static void render_editor(tx_context_t *ctx, interface_t *ui, char lines[4][21])
{
    editor_t *e = &ui->edit;
    char value[24], step[24];
    bool choice = e->field == FIELD_AXIS_INVERT || e->field == FIELD_SERVO_INVERT ||
        e->field == FIELD_CURVE_TYPE;

    if (e->field >= FIELD_SERVO_MIN && e->field <= FIELD_SERVO_INVERT)
        snprintf(lines[0], 21, "S%u %s", ui->servo + 1, e->label);
    else if (e->field == FIELD_MIX)
        snprintf(lines[0], 21, "S%u mix %s", ui->servo + 1, channels[ui->channel]);
    else if (e->field == FIELD_DEADZONE || e->field == FIELD_AXIS_INVERT)
        snprintf(lines[0], 21, "J%u%c %s", ui->channel / 2 + 1,
                 ui->channel % 2 ? 'Y' : 'X', e->label);
    else if (e->field == FIELD_IMU_MAX)
        snprintf(lines[0], 21, "%s max angle", imu_axes[ui->channel]);
    else
        snprintf(lines[0], 21, "%s %s", channels[ui->channel],
                 e->field == FIELD_CURVE_TYPE ? "curve" : "intensity");

    if (e->field == FIELD_CURVE_TYPE)
        snprintf(value, sizeof(value), "%s", curve_types[e->value]);
    else if (choice)
        snprintf(value, sizeof(value), "%s", e->value ? "ON" : "OFF");
    else if (e->field == FIELD_IMU_MAX) {
        snprintf(value, sizeof(value), "%d.%02d deg", e->value / 100, e->value % 100);
        snprintf(step, sizeof(step), "%d deg", e->steps[e->step] / 100);
    } else if (e->field == FIELD_MIX) {
        format_mix(value, sizeof(value), e->value);
        format_mix(step, sizeof(step), e->steps[e->step]);
    } else {
        const char *unit = e->field == FIELD_DEADZONE ? " ADC" :
            e->field == FIELD_CURVE_INTENSITY ? "%" : " us";
        snprintf(value, sizeof(value), "%d%s", e->value, unit);
        snprintf(step, sizeof(step), "%d%s", e->steps[e->step], unit);
    }
    snprintf(lines[1], 21, "%.20s", value);
    if (!choice) snprintf(lines[2], 21, "Step: %.14s", step);
    if (e->field == FIELD_DEADZONE)
        render_deadzone(ctx, ui, lines);
    soft_keys(lines[3], "Canc", choice ? "v" : "-", "OK", choice ? "^" : "+", choice ? "" : "Step");
}

static void render_menu(interface_t *ui, char lines[4][21])
{
    menu_t menu = *current(ui);
    const char *const *items = main_items;
    const char *title = NULL;
    switch (menu.screen) {
    case MAIN_MENU: break;
    case MODE_MENU: items = modes; title = "Control mode"; break;
    case TX_MENU: items = tx_items; break;
    case DEADZONE_MENU: items = axes; title = "Deadzone"; break;
    case INVERT_MENU: items = axes; title = "Invert axis"; break;
    case IMU_MENU: items = imu_axes; title = "IMU max angle"; break;
    case RX_MENU: items = rx_items; break;
    case MIX_PRESET_MENU: items = mix_preset_items; title = "Mixing presets"; break;
    case SERVO_MENU: items = servos; title = "Servo settings"; break;
    case MIX_SERVO_MENU: items = servos; title = "Mixing servo"; break;
    case SERVO_FIELDS: items = servo_fields; title = servos[ui->servo]; break;
    case CURVE_MENU: items = channels; title = "Curve channel"; break;
    case CURVE_FIELDS: items = curve_fields; title = channels[ui->channel]; break;
    case MIX_CHANNEL_MENU: items = channels; title = servos[ui->servo]; break;
    default: break;
    }
    unsigned rows = title ? 2 : 3;
    unsigned offset = title ? 1 : 0;
    unsigned first = menu.selected >= rows ? menu.selected - rows + 1 : 0;
    if (title) snprintf(lines[0], 21, "%s", title);
    for (unsigned i = 0; i < rows && first + i < menu_count(menu.screen); i++) {
        unsigned index = first + i;
        char marker = index == menu.selected ? '>' : ' ';
        char *line = lines[offset + i];
        switch (menu.screen) {
        case SERVO_FIELDS: {
            const servo_config_t *servo = &ui->rx.servos[ui->servo];
            if (index == 3)
                snprintf(line, 21, "%c %s: %s", marker, items[index], servo->inverted ? "ON" : "OFF");
            else {
                const unsigned values[] = {servo->min_us, servo->center_us, servo->max_us};
                snprintf(line, 21, "%c %-7s %4u us", marker, items[index], values[index]);
            }
            break;
        }
        case CURVE_FIELDS:
            if (index == 0)
                snprintf(line, 21, "%c Type: %s", marker, curve_types[ui->rx.curves[ui->channel].type]);
            else
                snprintf(line, 21, "%c Intensity: %u%%", marker, ui->rx.curves[ui->channel].intensity);
            break;
        case MIX_CHANNEL_MENU: {
            char value[12];
            format_mix(value, sizeof(value), ui->rx.mixing[ui->servo][index]);
            snprintf(line, 21, "%c %-5s %.11s", marker, items[index], value);
            break;
        }
        default:
            snprintf(line, 21, "%c %s", marker, items[index]);
            break;
        }
    }
    // Reservar a última coluna do primeiro conteúdo para alterações pendentes.
    if (ui->dirty) {
        size_t len = strlen(lines[0]);
        if (len < 19)
            memset(lines[0] + len, ' ', 19 - len);
        lines[0][19] = '*';
        lines[0][20] = '\0';
    }
    soft_keys(lines[3], "Back", "v", "OK", "^", "Home");
}

static esp_err_t render(tx_context_t *ctx, interface_t *ui)
{
    char lines[4][21] = {0};
    switch (ui->modal) {
    case NAVIGATION:
        if (current(ui)->screen == HOME) render_home(ctx, lines);
        else render_menu(ui, lines);
        break;
    case EDIT_VALUE: render_editor(ctx, ui, lines); break;
    case STICK_CENTER:
        strcpy(lines[0], "Joystick center");
        strcpy(lines[1], "Release both sticks");
        joystick_sample_t sample;
        strcpy(lines[2], recent_sticks(ctx, &sample) ? "Hold still" : "No fresh sample");
        soft_keys(lines[3], "Canc", "", "OK", "", "");
        break;
    case STICK_RANGE:
        strcpy(lines[0], "Joystick range");
        strcpy(lines[1], "Move slowly to ends");
        joystick_sample_t range_sample;
        strcpy(lines[2], !recent_sticks(ctx, &range_sample) ? "No fresh sample" :
               tx_settings_valid(&ui->calibration) ? "Ready to confirm" : "Move all four axes");
        soft_keys(lines[3], "Canc", "", "OK", "", "");
        break;
    case IMU_ZERO:
        strcpy(lines[0], "IMU neutral");
        strcpy(lines[1], "Hold still at center");
        imu_sample_t sample_imu;
        if (!recent_imu(ctx, &sample_imu))
            strcpy(lines[2], "No fresh sample");
        soft_keys(lines[3], "Canc", "", "OK", "", "");
        break;
    case CONFIRM_EXIT: {
        const char *const options[] = {"Save & exit", "Discard & exit", "Keep editing"};
        for (unsigned i = 0; i < 3; i++)
            snprintf(lines[i], 21, "%c %s", i == ui->exit_selected ? '>' : ' ', options[i]);
        soft_keys(lines[3], "Back", "v", "OK", "^", "");
        break;
    }
    case WAIT_GET: strcpy(lines[1], "Reading RX..."); break;
    case WAIT_SET: strcpy(lines[1], "Saving RX..."); break;
    case WAIT_RECONCILE:
        strcpy(lines[0], "SET not confirmed");
        strcpy(lines[1], "Reading RX state...");
        break;
    case MESSAGE:
        snprintf(lines[0], 21, "%s", ui->message);
        soft_keys(lines[3], "Back", "", "OK", "", "Home");
        break;
    case SAVED:
        snprintf(lines[0], 21, "%s", ui->message);
        strcpy(lines[1], ui->depth == 0 ? "Returning home..." : "Returning to menu...");
        soft_keys(lines[3], "Back", "", "OK", "", "Home");
        break;
    }

    // LCD 20x4: atualizar apenas as linhas alteradas, sem limpar o ecrã.
    for (unsigned row = 0; row < 4; row++) {
        if (strcmp(lines[row], ui->displayed[row]) == 0)
            continue;
        esp_err_t err = lcd_line(row, lines[row]);
        if (err != ESP_OK)
            return err;
        strcpy(ui->displayed[row], lines[row]);
    }
    return ESP_OK;
}

void task_interface(void *arg)
{
    tx_context_t *ctx = arg;
    interface_t ui = {0};
    for (unsigned row = 0; row < 4; row++)
        ui.displayed[row][0] = '\1';

    // Dar tempo para ler a mensagem de arranque sem atrasar as outras tasks.
    bool online = ctx->diagnostics.lcd_online;
    bool initialized = online;
    if (online)
        vTaskDelay(pdMS_TO_TICKS(LCD_STARTUP_MS));
    int64_t next_check_us = esp_timer_get_time() + LCD_PROBE_PERIOD_MS * 1000;
    while (1) {
        process_result(ctx, &ui);
        int64_t now = esp_timer_get_time();

        if (!online) {
            // Não executar comandos de botões sem feedback visual.
            xQueueReset(ctx->button_queue);
            if (now >= next_check_us) {
                if ((initialized ? lcd_recover() : tx_lcd_retry_init()) == ESP_OK) {
                    initialized = true;
                    online = true;
                    for (unsigned row = 0; row < 4; row++)
                        ui.displayed[row][0] = '\1';
                    xQueueReset(ctx->button_queue);
                    taskENTER_CRITICAL(&ctx->diagnostics_lock);
                    ctx->diagnostics.lcd_online = true;
                    ctx->diagnostics.lcd_recoveries++;
                    taskEXIT_CRITICAL(&ctx->diagnostics_lock);
                    ESP_LOGI("LCD", "Reconnected; restoring interface");
                }
                next_check_us = esp_timer_get_time() +
                                (online ? LCD_PROBE_PERIOD_MS : LCD_RETRY_PERIOD_MS) * 1000;
            }
            if (!online) {
                vTaskDelay(pdMS_TO_TICKS(UI_REFRESH_MS));
                continue;
            }
        }

        // Detetar a desconexão mesmo quando nenhuma linha do menu muda.
        esp_err_t err = ESP_OK;
        if (now >= next_check_us) {
            err = lcd_probe();
            next_check_us = now + LCD_PROBE_PERIOD_MS * 1000;
        }
        if (err == ESP_OK) {
            if (ui.modal == STICK_RANGE)
                capture_ranges(ctx, &ui);
            err = render(ctx, &ui);
        }
        if (err != ESP_OK) {
            online = false;
            next_check_us = esp_timer_get_time() + LCD_RETRY_PERIOD_MS * 1000;
            taskENTER_CRITICAL(&ctx->diagnostics_lock);
            ctx->diagnostics.lcd_online = false;
            ctx->diagnostics.lcd_disconnects++;
            taskEXIT_CRITICAL(&ctx->diagnostics_lock);
            ESP_LOGW("LCD", "Disconnected (%s); retrying in %d ms", esp_err_to_name(err), LCD_RETRY_PERIOD_MS);
            continue;
        }

        button_id_t button;
        if (xQueueReceive(ctx->button_queue, &button, pdMS_TO_TICKS(UI_REFRESH_MS)) == pdTRUE)
            handle_button(ctx, &ui, button);
    }
}
