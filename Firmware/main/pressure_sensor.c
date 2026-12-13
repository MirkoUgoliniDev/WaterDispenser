// pressure_sensor.c
#include "pressure_sensor.h"
#include "adc_reader.h" // Includi il nuovo modulo generico
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "pressure_sensor";

// Variabili statiche specifiche del modulo pressione
static adc_reader_handle_t s_adc_reader = NULL; // Handle per l'istanza adc_reader
static int s_voltage_mv_at_adc_min;
static int s_voltage_mv_at_adc_max;
static float s_pressure_min_bar;
static float s_pressure_max_bar;

// Valore calcolato e protetto da mutex
static float s_current_pressure_bar = 0.0f;
static SemaphoreHandle_t s_data_mutex = NULL;
static bool s_is_initialized = false;

// Callback chiamata da adc_reader quando un nuovo valore in mV (dal pin ADC) è disponibile
static void pressure_adc_value_updated_cb(adc_reader_handle_t reader_handle, int voltage_at_adc_pin_mv, void *context) {
    if (!s_is_initialized || s_data_mutex == NULL) return;

    float calculated_pressure_bar = s_pressure_min_bar; // Default

    if ((s_voltage_mv_at_adc_max - s_voltage_mv_at_adc_min) == 0) {
        ESP_LOGE(TAG, "Errore: s_voltage_mv_at_adc_max e s_voltage_mv_at_adc_min sono uguali!");
    } else {
        if (voltage_at_adc_pin_mv <= s_voltage_mv_at_adc_min) {
            calculated_pressure_bar = s_pressure_min_bar;
        } else if (voltage_at_adc_pin_mv >= s_voltage_mv_at_adc_max) {
            calculated_pressure_bar = s_pressure_max_bar;
        } else {
            calculated_pressure_bar = s_pressure_min_bar +
                ((float)(voltage_at_adc_pin_mv - s_voltage_mv_at_adc_min) / (float)(s_voltage_mv_at_adc_max - s_voltage_mv_at_adc_min)) *
                (s_pressure_max_bar - s_pressure_min_bar);
        }
    }

    if (xSemaphoreTake(s_data_mutex, portMAX_DELAY) == pdTRUE) {
        s_current_pressure_bar = calculated_pressure_bar;
        xSemaphoreGive(s_data_mutex);
    }

    ESP_LOGI(TAG, "Valore ADC (pin): %d mV -> Pressione: %.2f bar",
             voltage_at_adc_pin_mv,
             s_current_pressure_bar);
}

esp_err_t pressure_sensor_init_and_start(
    adc_channel_t adc_channel,
    adc_atten_t atten,
    int voltage_mv_at_adc_min,
    int voltage_mv_at_adc_max,
    float pressure_min_bar,
    float pressure_max_bar,
    uint32_t read_interval_ms,
    bool simulate_data
) {
    if (s_is_initialized) {
        ESP_LOGW(TAG, "Modulo sensore pressione già inizializzato.");
        return ESP_OK;
    }

    // Validazione parametri specifici pressione
    if (voltage_mv_at_adc_max <= voltage_mv_at_adc_min) {
        ESP_LOGE(TAG, "voltage_mv_at_adc_max (%d mV) deve essere > voltage_mv_at_adc_min (%d mV)", voltage_mv_at_adc_max, voltage_mv_at_adc_min);
        return ESP_ERR_INVALID_ARG;
    }
    if (pressure_max_bar <= pressure_min_bar) {
        ESP_LOGE(TAG, "pressure_max_bar (%.2f bar) deve essere > pressure_min_bar (%.2f bar)", pressure_max_bar, pressure_min_bar);
        return ESP_ERR_INVALID_ARG;
    }

    s_voltage_mv_at_adc_min = voltage_mv_at_adc_min;
    s_voltage_mv_at_adc_max = voltage_mv_at_adc_max;
    s_pressure_min_bar = pressure_min_bar;
    s_pressure_max_bar = pressure_max_bar;

    s_data_mutex = xSemaphoreCreateMutex();
    if (s_data_mutex == NULL) {
        ESP_LOGE(TAG, "Impossibile creare mutex pressione.");
        return ESP_ERR_NO_MEM;
    }

    adc_reader_config_t reader_config = {
        .unit = DEFAULT_PRESSURE_ADC_UNIT,
        .channel = adc_channel,
        .atten = atten,
        .bitwidth = DEFAULT_PRESSURE_ADC_BITWIDTH,
        .read_interval_ms = (read_interval_ms > 0) ? read_interval_ms : DEFAULT_PRESSURE_READ_INTERVAL_MS,
        .simulate_data = simulate_data,
        // Per la simulazione della pressione, adc_reader si aspetta i mV *al pin ADC*
        .sim_adc_voltage_mv_min = s_voltage_mv_at_adc_min,
        .sim_adc_voltage_mv_max = s_voltage_mv_at_adc_max,
        .callback = pressure_adc_value_updated_cb,
        .callback_context = NULL,
        .log_tag_prefix = "PRES"
    };

    esp_err_t ret = adc_reader_init(&reader_config, &s_adc_reader);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Inizializzazione adc_reader per pressione fallita: %s", esp_err_to_name(ret));
        vSemaphoreDelete(s_data_mutex);
        s_data_mutex = NULL;
        return ret;
    }
    
    // Valori iniziali
    s_current_pressure_bar = s_pressure_min_bar;
    // Chiama la callback una volta per inizializzare con valori simulati se in simulazione, o valori min se reale
    if (simulate_data) {
        pressure_adc_value_updated_cb(s_adc_reader, s_voltage_mv_at_adc_min, NULL);
    } else {
        pressure_adc_value_updated_cb(s_adc_reader, s_voltage_mv_at_adc_min, NULL); // Inizializza con il minimo
    }

    s_is_initialized = true;
    ESP_LOGI(TAG, "Modulo sensore pressione inizializzato (Simulato: %s).", simulate_data ? "SI" : "NO");
    return ESP_OK;
}

float pressure_sensor_get_pressure_bar(void) {
    if (!s_is_initialized || s_data_mutex == NULL) return 0.0f;
    float pressure = 0.0f;
    if (xSemaphoreTake(s_data_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        pressure = s_current_pressure_bar;
        xSemaphoreGive(s_data_mutex);
    } else { ESP_LOGW(TAG, "Timeout mutex get_pressure_bar"); }
    return pressure;
}

void pressure_sensor_deinit(void) {
    if (!s_is_initialized) return;
    ESP_LOGI(TAG, "De-inizializzazione modulo pressione...");
    if (s_adc_reader) {
        adc_reader_deinit(s_adc_reader);
        s_adc_reader = NULL;
    }
    if (s_data_mutex) {
        vSemaphoreDelete(s_data_mutex);
        s_data_mutex = NULL;
    }
    s_is_initialized = false;
    ESP_LOGI(TAG, "Modulo pressione de-inizializzato.");
}