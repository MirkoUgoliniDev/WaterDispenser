#include "bistable_valve_handler.h" 
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"       

static const char *TAG_BVH = "bistable_valve";

// Struttura interna per mappare un ID valvola ai suoi pin di controllo DRV8833
typedef struct {
    gpio_num_t in1_pin; // Collegato a xIN1 dell'H-bridge
    gpio_num_t in2_pin; // Collegato a xIN2 dell'H-bridge
    bool initialized;   // Flag per tracciare se i pin per questa valvola sono validi/configurati
} valve_control_pins_config_t;

// Array di configurazione per i pin delle 5 valvole.
static valve_control_pins_config_t s_valve_pin_map[VALVE_ID_COUNT];
static bool s_gpios_initialized = false;

// Convenzione per la polarità degli impulsi:
// Per COMANDO_APRI (open_command = true): IN1=HIGH, IN2=LOW
// Per COMANDO_CHIUDI (open_command = false): IN1=LOW, IN2=HIGH
// Stato COAST (nessuna alimentazione, dopo l'impulso): IN1=LOW, IN2=LOW

esp_err_t bistable_valve_handler_init(void) {
    if (s_gpios_initialized) {
        ESP_LOGW(TAG_BVH, "Handler valvole bistabili già inizializzato.");
        return ESP_OK;
    }
    ESP_LOGI(TAG_BVH, "Inizializzazione GPIO per elettrovalvole bistabili...");

    // Mappatura e validazione pin
    s_valve_pin_map[VALVE_ID_1] = (valve_control_pins_config_t){DRV1_AIN1_GPIO, DRV1_AIN2_GPIO, false};
    s_valve_pin_map[VALVE_ID_2] = (valve_control_pins_config_t){DRV1_BIN1_GPIO, DRV1_BIN2_GPIO, false};
    s_valve_pin_map[VALVE_ID_3] = (valve_control_pins_config_t){DRV2_AIN1_GPIO, DRV2_AIN2_GPIO, false};
    s_valve_pin_map[VALVE_ID_4] = (valve_control_pins_config_t){DRV2_BIN1_GPIO, DRV2_BIN2_GPIO, false};
    s_valve_pin_map[VALVE_ID_5] = (valve_control_pins_config_t){DRV3_AIN1_GPIO, DRV3_AIN2_GPIO, false};

    uint64_t pin_mask_valve_control = 0;
    for (int i = 0; i < VALVE_ID_COUNT; i++) {
        if (GPIO_IS_VALID_OUTPUT_GPIO(s_valve_pin_map[i].in1_pin) && GPIO_IS_VALID_OUTPUT_GPIO(s_valve_pin_map[i].in2_pin)) {
            pin_mask_valve_control |= (1ULL << s_valve_pin_map[i].in1_pin);
            pin_mask_valve_control |= (1ULL << s_valve_pin_map[i].in2_pin);
            s_valve_pin_map[i].initialized = true;
        } else {
            ESP_LOGE(TAG_BVH, "Pin non validi per valvola ID %d: IN1=%d, IN2=%d. Controlla config.h!",
                     i, (int)s_valve_pin_map[i].in1_pin, (int)s_valve_pin_map[i].in2_pin);
            // Non restituisce errore qui, ma la valvola non sarà utilizzabile.
            // Oppure potresti decidere di restituire ESP_ERR_INVALID_ARG se tutti i pin devono essere validi.
        }
    }

    if (pin_mask_valve_control == 0) {
        ESP_LOGE(TAG_BVH, "Nessun pin di controllo valvola valido configurato!");
        return ESP_ERR_INVALID_ARG; // Nessuna valvola può essere controllata
    }

    if (!GPIO_IS_VALID_OUTPUT_GPIO(COMMON_NSLEEP_GPIO)) {
        ESP_LOGE(TAG_BVH, "Pin nSLEEP comune (%d) non valido. Controlla config.h!", (int)COMMON_NSLEEP_GPIO);
        return ESP_ERR_INVALID_ARG;
    }
    uint64_t pin_mask_nsleep = (1ULL << COMMON_NSLEEP_GPIO);

    gpio_config_t io_conf_valves = {
        .pin_bit_mask = pin_mask_valve_control,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t ret = gpio_config(&io_conf_valves);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG_BVH, "Errore configurazione GPIO controllo valvole: %s", esp_err_to_name(ret));
        return ret;
    }

    gpio_config_t io_conf_nsleep = {
        .pin_bit_mask = pin_mask_nsleep,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ret = gpio_config(&io_conf_nsleep);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG_BVH, "Errore configurazione GPIO nSLEEP: %s", esp_err_to_name(ret));
        // Considera il rollback della configurazione dei pin delle valvole se necessario
        return ret;
    }

    // Inizializzazione dello stato
    for (int i = 0; i < VALVE_ID_COUNT; i++) {
        if (s_valve_pin_map[i].initialized) {
            gpio_set_level(s_valve_pin_map[i].in1_pin, 0);
            gpio_set_level(s_valve_pin_map[i].in2_pin, 0);
        }
    }
    gpio_set_level(COMMON_NSLEEP_GPIO, 0); // Driver in SLEEP

    s_gpios_initialized = true;
    ESP_LOGI(TAG_BVH, "GPIO per elettrovalvole bistabili inizializzati. Driver DRV8833 in SLEEP.");
    return ESP_OK;
}

void bistable_valve_handler_enable_drivers(void) {
    if (!s_gpios_initialized || !GPIO_IS_VALID_GPIO(COMMON_NSLEEP_GPIO)) return;
    gpio_set_level(COMMON_NSLEEP_GPIO, 1);
    vTaskDelay(pdMS_TO_TICKS(2)); // tWAKE
    ESP_LOGD(TAG_BVH, "Driver DRV8833 ATTIVATI (nSLEEP HIGH)");
}

void bistable_valve_handler_disable_drivers(void) {
    if (!s_gpios_initialized || !GPIO_IS_VALID_GPIO(COMMON_NSLEEP_GPIO)) return;
    for (int i = 0; i < VALVE_ID_COUNT; i++) {
        if (s_valve_pin_map[i].initialized) {
            gpio_set_level(s_valve_pin_map[i].in1_pin, 0);
            gpio_set_level(s_valve_pin_map[i].in2_pin, 0);
        }
    }
    gpio_set_level(COMMON_NSLEEP_GPIO, 0);
    ESP_LOGD(TAG_BVH, "Driver DRV8833 DISATTIVATI (nSLEEP LOW, valvole in COAST)");
}

// Funzione interna statica per applicare l'impulso
static void apply_pulse_to_valve(gpio_num_t in1_pin, gpio_num_t in2_pin, bool open_pulse_polarity) {
    if (open_pulse_polarity) { // APRI: IN1=H, IN2=L
        gpio_set_level(in1_pin, 1);
        gpio_set_level(in2_pin, 0);
        ESP_LOGD(TAG_BVH, "Impulso APRI: IN1(GPIO%d)=H, IN2(GPIO%d)=L", (int)in1_pin, (int)in2_pin);
    } else { // CHIUDI: IN1=L, IN2=H
        gpio_set_level(in1_pin, 0);
        gpio_set_level(in2_pin, 1);
        ESP_LOGD(TAG_BVH, "Impulso CHIUDI: IN1(GPIO%d)=L, IN2(GPIO%d)=H", (int)in1_pin, (int)in2_pin);
    }

    vTaskDelay(pdMS_TO_TICKS(VALVE_PULSE_DURATION_MS));

    // COAST dopo l'impulso: IN1=L, IN2=L
    gpio_set_level(in1_pin, 0);
    gpio_set_level(in2_pin, 0);
    ESP_LOGD(TAG_BVH, "Fine Impulso: IN1(GPIO%d)=L, IN2(GPIO%d)=L (COAST)", (int)in1_pin, (int)in2_pin);
}

esp_err_t bistable_valve_pulse(bistable_valve_id_t valve_id, bool open_command) {
    if (!s_gpios_initialized) {
        ESP_LOGE(TAG_BVH, "Handler valvole non inizializzato.");
        return ESP_FAIL;
    }
    if (valve_id >= VALVE_ID_COUNT || !s_valve_pin_map[valve_id].initialized) {
        ESP_LOGE(TAG_BVH, "ID valvola %d non valido o pin non inizializzati.", valve_id);
        return ESP_ERR_INVALID_ARG;
    }

    ESP_LOGI(TAG_BVH, "Comando impulso per valvola ID %d -> %s", valve_id, open_command ? "APRI" : "CHIUDI");

    bistable_valve_handler_enable_drivers();
    apply_pulse_to_valve(s_valve_pin_map[valve_id].in1_pin, s_valve_pin_map[valve_id].in2_pin, open_command);
    bistable_valve_handler_disable_drivers();

    return ESP_OK;
}

void bistable_valve_handler_deinit(void) {
    if (!s_gpios_initialized) {
        ESP_LOGI(TAG_BVH, "Handler valvole non inizializzato, nessuna de-inizializzazione necessaria.");
        return;
    }
    ESP_LOGI(TAG_BVH, "De-inizializzazione GPIO valvole bistabili...");

    bistable_valve_handler_disable_drivers(); // Assicura che i driver siano in sleep e i pin in coast

    // Resetta i pin GPIO configurati da questo modulo
    // Questo li riporta a uno stato di input ad alta impedenza, disabilitando pull-up/down.
    for (int i = 0; i < VALVE_ID_COUNT; i++) {
        if (s_valve_pin_map[i].initialized) {
            if(GPIO_IS_VALID_GPIO(s_valve_pin_map[i].in1_pin)) gpio_reset_pin(s_valve_pin_map[i].in1_pin);
            if(GPIO_IS_VALID_GPIO(s_valve_pin_map[i].in2_pin)) gpio_reset_pin(s_valve_pin_map[i].in2_pin);
            s_valve_pin_map[i].initialized = false; // Marca come non inizializzati
        }
    }
    if (GPIO_IS_VALID_GPIO(COMMON_NSLEEP_GPIO)) {
        gpio_reset_pin(COMMON_NSLEEP_GPIO);
    }

    s_gpios_initialized = false;
    ESP_LOGI(TAG_BVH, "GPIO per valvole bistabili de-inizializzati.");
}
