#include "bistable_valve_handler.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

static const char *TAG_BVH = "bistable_valve";

// DRV8833 wake-up time from nSLEEP high to outputs ready (datasheet tWAKE, max 1 ms).
// Waited with a busy loop: with CONFIG_FREERTOS_HZ=100, pdMS_TO_TICKS(2) evaluates to 0
// and vTaskDelay(0) would not wait at all.
#define DRV8833_WAKE_TIME_US 1500

// Control pins of one H-bridge (xIN1/xIN2 of a DRV8833) driving one latching valve.
typedef struct {
    gpio_num_t in1_pin;
    gpio_num_t in2_pin;
    bool initialized;   // true when both pins are valid outputs and configured
} valve_control_pins_config_t;

static valve_control_pins_config_t s_valve_pin_map[VALVE_ID_COUNT];
static bool s_gpios_initialized = false;

// Serializes pulses. All DRV8833s share one nSLEEP line and disable_drivers() drives every
// INx low, so two concurrent pulses would cut each other short. Statically allocated so it
// cannot fail and never has to be freed. Owner: this module.
static StaticSemaphore_t s_valve_mutex_buf;
static SemaphoreHandle_t s_valve_mutex = NULL;

// Pulse polarity convention:
//   OPEN  pulse: IN1=HIGH, IN2=LOW
//   CLOSE pulse: IN1=LOW,  IN2=HIGH
//   COAST (coil not driven, after every pulse): IN1=LOW, IN2=LOW

// Drives every valve input low (coast). Safe to call at any time.
static void all_valve_inputs_low(void) {
    for (int i = 0; i < VALVE_ID_COUNT; i++) {
        if (s_valve_pin_map[i].initialized) {
            gpio_set_level(s_valve_pin_map[i].in1_pin, 0);
            gpio_set_level(s_valve_pin_map[i].in2_pin, 0);
        }
    }
}

// Wakes the DRV8833s (nSLEEP high). Must always be paired with disable_drivers().
static void enable_drivers(void) {
    gpio_set_level(COMMON_NSLEEP_GPIO, 1);
    esp_rom_delay_us(DRV8833_WAKE_TIME_US);
    ESP_LOGD(TAG_BVH, "Driver DRV8833 ATTIVATI (nSLEEP HIGH)");
}

// Puts every valve in coast and the DRV8833s back to sleep (nSLEEP low).
static void disable_drivers(void) {
    all_valve_inputs_low();
    gpio_set_level(COMMON_NSLEEP_GPIO, 0);
    ESP_LOGD(TAG_BVH, "Driver DRV8833 DISATTIVATI (nSLEEP LOW, valvole in COAST)");
}

esp_err_t bistable_valve_handler_init(void) {
    if (s_gpios_initialized) {
        ESP_LOGW(TAG_BVH, "Handler valvole bistabili già inizializzato.");
        return ESP_OK;
    }
    ESP_LOGI(TAG_BVH, "Inizializzazione GPIO per elettrovalvole bistabili...");

    // Lazy creation is race-free because init is called only from app_main (one task).
    if (s_valve_mutex == NULL) {
        s_valve_mutex = xSemaphoreCreateMutexStatic(&s_valve_mutex_buf);
    }

    s_valve_pin_map[VALVE_ID_1] = (valve_control_pins_config_t){DRV1_AIN1_GPIO, DRV1_AIN2_GPIO, false};
    s_valve_pin_map[VALVE_ID_2] = (valve_control_pins_config_t){DRV1_BIN1_GPIO, DRV1_BIN2_GPIO, false};
    s_valve_pin_map[VALVE_ID_3] = (valve_control_pins_config_t){DRV2_AIN1_GPIO, DRV2_AIN2_GPIO, false};
    s_valve_pin_map[VALVE_ID_4] = (valve_control_pins_config_t){DRV2_BIN1_GPIO, DRV2_BIN2_GPIO, false};
    s_valve_pin_map[VALVE_ID_5] = (valve_control_pins_config_t){DRV3_AIN1_GPIO, DRV3_AIN2_GPIO, false};

    if (!GPIO_IS_VALID_OUTPUT_GPIO(COMMON_NSLEEP_GPIO)) {
        ESP_LOGE(TAG_BVH, "Pin nSLEEP comune (%d) non valido. Controlla config.h!", (int)COMMON_NSLEEP_GPIO);
        return ESP_ERR_INVALID_ARG;
    }

    // pins_valid[] is used below instead of testing the mask bits: shifting by an invalid pin
    // number (GPIO_NUM_NC = -1) would be undefined behaviour.
    bool pins_valid[VALVE_ID_COUNT] = {false};
    uint64_t pin_mask_valve_control = 0;
    for (int i = 0; i < VALVE_ID_COUNT; i++) {
        if (GPIO_IS_VALID_OUTPUT_GPIO(s_valve_pin_map[i].in1_pin) && GPIO_IS_VALID_OUTPUT_GPIO(s_valve_pin_map[i].in2_pin)) {
            pins_valid[i] = true;
            pin_mask_valve_control |= (1ULL << s_valve_pin_map[i].in1_pin);
            pin_mask_valve_control |= (1ULL << s_valve_pin_map[i].in2_pin);
        } else {
            // The valve stays unusable: bistable_valve_pulse() will reject its ID.
            ESP_LOGE(TAG_BVH, "Pin non validi per valvola ID %d: IN1=%d, IN2=%d. Controlla config.h!",
                     i, (int)s_valve_pin_map[i].in1_pin, (int)s_valve_pin_map[i].in2_pin);
        }
    }
    if (pin_mask_valve_control == 0) {
        ESP_LOGE(TAG_BVH, "Nessun pin di controllo valvola valido configurato!");
        return ESP_ERR_INVALID_ARG;
    }

    // Preload the output latches with LOW before switching the pins to output mode, so that
    // neither nSLEEP nor any INx can glitch high while being configured.
    gpio_set_level(COMMON_NSLEEP_GPIO, 0);
    for (int i = 0; i < VALVE_ID_COUNT; i++) {
        if (pins_valid[i]) {
            gpio_set_level(s_valve_pin_map[i].in1_pin, 0);
            gpio_set_level(s_valve_pin_map[i].in2_pin, 0);
        }
    }

    // nSLEEP is configured first: once it is a driven LOW output the drivers stay asleep
    // whatever happens to the INx pins afterwards.
    gpio_config_t io_conf_nsleep = {
        .pin_bit_mask = (1ULL << COMMON_NSLEEP_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t ret = gpio_config(&io_conf_nsleep);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG_BVH, "Errore configurazione GPIO nSLEEP: %s", esp_err_to_name(ret));
        return ret;
    }
    gpio_set_level(COMMON_NSLEEP_GPIO, 0);

    gpio_config_t io_conf_valves = {
        .pin_bit_mask = pin_mask_valve_control,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ret = gpio_config(&io_conf_valves);
    if (ret != ESP_OK) {
        // nSLEEP is already a LOW output: leave it like that (drivers asleep) instead of
        // resetting it, because gpio_reset_pin() would enable the internal pull-up.
        ESP_LOGE(TAG_BVH, "Errore configurazione GPIO controllo valvole: %s", esp_err_to_name(ret));
        return ret;
    }

    for (int i = 0; i < VALVE_ID_COUNT; i++) {
        if (pins_valid[i]) {
            s_valve_pin_map[i].initialized = true;
        }
    }
    all_valve_inputs_low();

    s_gpios_initialized = true;
    ESP_LOGI(TAG_BVH, "GPIO per elettrovalvole bistabili inizializzati. Driver DRV8833 in SLEEP.");
    return ESP_OK;
}

// Drives one H-bridge for the pulse duration, then returns it to coast.
// Caller must hold s_valve_mutex and have woken the drivers.
static void apply_pulse_to_valve(gpio_num_t in1_pin, gpio_num_t in2_pin, bool open_pulse_polarity) {
    if (open_pulse_polarity) {
        gpio_set_level(in2_pin, 0);
        gpio_set_level(in1_pin, 1);
        ESP_LOGD(TAG_BVH, "Impulso APRI: IN1(GPIO%d)=H, IN2(GPIO%d)=L", (int)in1_pin, (int)in2_pin);
    } else {
        gpio_set_level(in1_pin, 0);
        gpio_set_level(in2_pin, 1);
        ESP_LOGD(TAG_BVH, "Impulso CHIUDI: IN1(GPIO%d)=L, IN2(GPIO%d)=H", (int)in1_pin, (int)in2_pin);
    }

    // vTaskDelay(n) can return up to one tick early (it counts tick boundaries, not elapsed
    // time). The extra tick guarantees the coil is driven for at least VALVE_PULSE_DURATION_MS.
    vTaskDelay(pdMS_TO_TICKS(VALVE_PULSE_DURATION_MS) + 1);

    gpio_set_level(in1_pin, 0);
    gpio_set_level(in2_pin, 0);
    ESP_LOGD(TAG_BVH, "Fine Impulso: IN1(GPIO%d)=L, IN2(GPIO%d)=L (COAST)", (int)in1_pin, (int)in2_pin);
}

esp_err_t bistable_valve_pulse(bistable_valve_id_t valve_id, bool open_command) {
    if (s_valve_mutex == NULL) {
        ESP_LOGE(TAG_BVH, "Handler valvole non inizializzato.");
        return ESP_ERR_INVALID_STATE;
    }
    if (valve_id >= VALVE_ID_COUNT) {
        ESP_LOGE(TAG_BVH, "ID valvola %d non valido.", valve_id);
        return ESP_ERR_INVALID_ARG;
    }

    // One pulse at a time. The state checks are done while holding the mutex, so a concurrent
    // deinit cannot release the pins between the check and the pulse. Single exit below: the
    // mutex is always released and the drivers are always left asleep.
    // The pulse delay runs with the mutex held on purpose: that is exactly what it serializes.
    xSemaphoreTake(s_valve_mutex, portMAX_DELAY);
    esp_err_t ret = ESP_OK;
    if (!s_gpios_initialized) {
        ESP_LOGE(TAG_BVH, "Handler valvole non inizializzato.");
        ret = ESP_ERR_INVALID_STATE;
    } else if (!s_valve_pin_map[valve_id].initialized) {
        ESP_LOGE(TAG_BVH, "Pin della valvola ID %d non inizializzati.", valve_id);
        ret = ESP_ERR_INVALID_ARG;
    } else {
        ESP_LOGI(TAG_BVH, "Comando impulso per valvola ID %d -> %s", valve_id, open_command ? "APRI" : "CHIUDI");
        enable_drivers();
        apply_pulse_to_valve(s_valve_pin_map[valve_id].in1_pin, s_valve_pin_map[valve_id].in2_pin, open_command);
        disable_drivers();
    }
    xSemaphoreGive(s_valve_mutex);
    return ret;
}

void bistable_valve_handler_deinit(void) {
    if (!s_gpios_initialized) {
        ESP_LOGI(TAG_BVH, "Handler valvole non inizializzato, nessuna de-inizializzazione necessaria.");
        return;
    }
    ESP_LOGI(TAG_BVH, "De-inizializzazione GPIO valvole bistabili...");

    // Wait for a pulse in progress to finish before touching the pins.
    xSemaphoreTake(s_valve_mutex, portMAX_DELAY);
    disable_drivers();

    // Keep nSLEEP and every INx as driven LOW outputs instead of calling gpio_reset_pin():
    // reset enables the internal pull-up, which on nSLEEP would fight the 100k pull-down R17
    // (PCB rev 0.2) and could wake the DRV8833s, and on the INx would fight the driver
    // pull-downs (~20 uA each).
    for (int i = 0; i < VALVE_ID_COUNT; i++) {
        s_valve_pin_map[i].initialized = false;
    }

    s_gpios_initialized = false;
    xSemaphoreGive(s_valve_mutex);
    ESP_LOGI(TAG_BVH, "GPIO per valvole bistabili de-inizializzati (nSLEEP resta LOW).");
}
