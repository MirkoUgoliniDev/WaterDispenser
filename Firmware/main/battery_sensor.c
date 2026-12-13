// battery_sensor.c
#include "battery_sensor.h"
#include "adc_reader.h" 
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h" 
#include <math.h>

static const char *TAG = "battery_sensor";

// Variabili statiche specifiche del modulo batteria
static adc_reader_handle_t s_adc_reader = NULL; // Handle per l'istanza adc_reader
static float s_voltage_divider_factor;
static int s_min_battery_mv; // Tensione REALE della batteria per 0%
static int s_max_battery_mv; // Tensione REALE della batteria per 100%

// Valori calcolati e protetti da mutex
static float s_current_battery_voltage_V = 0.0f;
static uint8_t s_current_battery_percentage = 0; // 0-100%
static bool s_has_valid_reading = false;      // false until the first real/simulated sample
static SemaphoreHandle_t s_data_mutex = NULL;
static bool s_is_initialized = false;

// Callback chiamata da adc_reader quando un nuovo valore in mV (dal pin ADC) è disponibile
// Runs in the adc_reader task. It does not test s_is_initialized: the reader task takes its
// first sample immediately, before battery_sensor_init_and_start() has returned. The mutex is
// created before the reader starts and deleted only after the reader has been stopped.
static void battery_adc_value_updated_cb(adc_reader_handle_t reader_handle, int voltage_at_adc_pin_mv, void *context) {
    if (s_data_mutex == NULL) return;

    if (voltage_at_adc_pin_mv == ADC_READER_VOLTAGE_INVALID) {
        // The reader keeps failing: drop the last value so the getters report "unknown".
        if (xSemaphoreTake(s_data_mutex, portMAX_DELAY) == pdTRUE) {
            s_has_valid_reading = false;
            xSemaphoreGive(s_data_mutex);
        }
        return;
    }

    // context qui potrebbe essere usato se avessimo più istanze di battery_sensor,
    // ma per una singola istanza globale come questa, possiamo accedere direttamente alle statiche.

    float battery_voltage_actual_V = (float)voltage_at_adc_pin_mv * s_voltage_divider_factor / 1000.0f;
    uint8_t battery_percent_actual = 0;

    if ((s_max_battery_mv - s_min_battery_mv) == 0) { // Evita divisione per zero
        battery_percent_actual = 0;
         ESP_LOGE(TAG, "Errore: s_max_battery_mv e s_min_battery_mv sono uguali!");
    } else {
        float current_battery_mv = battery_voltage_actual_V * 1000.0f;
        if (current_battery_mv <= s_min_battery_mv) {
            battery_percent_actual = 0;
        } else if (current_battery_mv >= s_max_battery_mv) {
            battery_percent_actual = 100;
        } else {
            battery_percent_actual = (uint8_t)(
                ((current_battery_mv - s_min_battery_mv) / (float)(s_max_battery_mv - s_min_battery_mv)) * 100.0f
            );
        }
    }
    if (battery_percent_actual > 100) battery_percent_actual = 100; // Clamp

    if (xSemaphoreTake(s_data_mutex, portMAX_DELAY) == pdTRUE) {
        s_current_battery_voltage_V = battery_voltage_actual_V;
        s_current_battery_percentage = battery_percent_actual;
        s_has_valid_reading = true;
        xSemaphoreGive(s_data_mutex);
    }

    // Log the local copies: the shared values must not be read outside the mutex.
    ESP_LOGI(TAG, "Valore ADC (pin): %d mV -> Vbat: %.2f V, Percentuale: %d%%",
             voltage_at_adc_pin_mv,
             battery_voltage_actual_V,
             battery_percent_actual);
}

esp_err_t battery_sensor_init_and_start(
    adc_channel_t adc_channel,
    adc_atten_t atten,
    float voltage_divider_factor,
    int min_battery_voltage_mv,
    int max_battery_voltage_mv,
    uint32_t read_interval_ms,
    bool simulate_data
) {
    if (s_is_initialized) {
        ESP_LOGW(TAG, "Modulo sensore batteria già inizializzato.");
        return ESP_OK;
    }

    // Validazione parametri specifici batteria
    if (voltage_divider_factor <= 0.0f) {
        ESP_LOGE(TAG, "Fattore partitore di tensione deve essere > 0.");
        return ESP_ERR_INVALID_ARG;
    }
    if (max_battery_voltage_mv <= min_battery_voltage_mv) {
        ESP_LOGE(TAG, "max_battery_voltage_mv (%d) deve essere > min_battery_voltage_mv (%d).", max_battery_voltage_mv, min_battery_voltage_mv);
        return ESP_ERR_INVALID_ARG;
    }

    s_voltage_divider_factor = voltage_divider_factor > 0 ? voltage_divider_factor : DEFAULT_BATTERY_VOLTAGE_DIVIDER_FACTOR;
    s_min_battery_mv = min_battery_voltage_mv;
    s_max_battery_mv = max_battery_voltage_mv;

    s_has_valid_reading = false;
    s_data_mutex = xSemaphoreCreateMutex();
    if (s_data_mutex == NULL) {
        ESP_LOGE(TAG, "Impossibile creare mutex batteria.");
        return ESP_ERR_NO_MEM;
    }

    // Valori simulati per adc_reader devono essere tensioni *al pin ADC*
    // Quindi, dividiamo le tensioni reali della batteria per il fattore del partitore.
    int sim_adc_mv_min = (int)((float)s_min_battery_mv / s_voltage_divider_factor);
    int sim_adc_mv_max = (int)((float)s_max_battery_mv / s_voltage_divider_factor);


    adc_reader_config_t reader_config = {
        .unit = DEFAULT_BATTERY_ADC_UNIT, // Preso dai default del sensore
        .channel = adc_channel,
        .atten = atten,
        .bitwidth = DEFAULT_BATTERY_ADC_BITWIDTH, // Preso dai default del sensore
        .read_interval_ms = (read_interval_ms > 0) ? read_interval_ms : DEFAULT_BATTERY_READ_INTERVAL_MS,
        .simulate_data = simulate_data,
        .sim_adc_voltage_mv_min = sim_adc_mv_min,
        .sim_adc_voltage_mv_max = sim_adc_mv_max,
        .callback = battery_adc_value_updated_cb,
        .callback_context = NULL, // Non serve contesto specifico per una singola istanza globale
        .log_tag_prefix = "BATT"
    };

    esp_err_t ret = adc_reader_init(&reader_config, &s_adc_reader);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Inizializzazione adc_reader per batteria fallita: %s", esp_err_to_name(ret));
        vSemaphoreDelete(s_data_mutex);
        s_data_mutex = NULL;
        return ret;
    }

    // No fake initial value: until the first sample arrives the getters report "unknown"
    // (NAN / 0xFF), so the coordinator never sees a spurious 0 % battery at boot.


    s_is_initialized = true;
    ESP_LOGI(TAG, "Modulo sensore batteria inizializzato (Simulato: %s).", simulate_data ? "SI" : "NO");
    return ESP_OK;
}

float battery_sensor_get_voltage_V(void) {
    if (!s_is_initialized || s_data_mutex == NULL) return NAN;
    float voltage = NAN;
    if (xSemaphoreTake(s_data_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (s_has_valid_reading) voltage = s_current_battery_voltage_V;
        xSemaphoreGive(s_data_mutex);
    } else { ESP_LOGW(TAG, "Timeout mutex get_voltage_V"); }
    return voltage;
}

uint8_t battery_sensor_get_percentage(void) {
    if (!s_is_initialized || s_data_mutex == NULL) return BATTERY_PERCENTAGE_UNKNOWN;
    uint8_t percentage = BATTERY_PERCENTAGE_UNKNOWN;
    if (xSemaphoreTake(s_data_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (s_has_valid_reading) percentage = s_current_battery_percentage;
        xSemaphoreGive(s_data_mutex);
    } else { ESP_LOGW(TAG, "Timeout mutex get_percentage"); }
    return percentage;
}

uint8_t battery_sensor_get_zigbee_percentage(void) {
    if (!s_is_initialized || s_data_mutex == NULL) return BATTERY_PERCENTAGE_UNKNOWN;
    uint8_t zigbee_percent = BATTERY_PERCENTAGE_UNKNOWN;
    if (xSemaphoreTake(s_data_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        // ZCL BatteryPercentageRemaining uses 0.5 % steps: 0..200.
        if (s_has_valid_reading) zigbee_percent = s_current_battery_percentage * 2;
        xSemaphoreGive(s_data_mutex);
    } else { ESP_LOGW(TAG, "Timeout mutex get_zigbee_percentage"); }
    return zigbee_percent;
}

void battery_sensor_deinit(void) {
    if (!s_is_initialized) return;
    ESP_LOGI(TAG, "De-inizializzazione modulo batteria...");
    if (s_adc_reader) {
        adc_reader_deinit(s_adc_reader);
        s_adc_reader = NULL;
    }
    if (s_data_mutex) {
        vSemaphoreDelete(s_data_mutex);
        s_data_mutex = NULL;
    }
    s_has_valid_reading = false;
    s_is_initialized = false;
    ESP_LOGI(TAG, "Modulo batteria de-inizializzato.");
}