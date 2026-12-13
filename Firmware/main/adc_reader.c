#include "adc_reader.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_random.h"
#include "esp_system.h"
#include <string.h>
#include <limits.h>


// Definizione della struttura dell'istanza (non più opaca qui)
struct adc_reader_instance_s {
    adc_unit_t unit;
    adc_channel_t channel;
    adc_atten_t atten;
    adc_bitwidth_t bitwidth;
    adc_oneshot_unit_handle_t adc_hw_handle;     // Handle hardware per l'unità ADC
    adc_cali_handle_t adc_cali_hw_handle;  // Handle hardware per la calibrazione
    bool calibrated;

    uint32_t read_interval_ms;
    bool simulate_data;
    int sim_adc_voltage_mv_min;
    int sim_adc_voltage_mv_max;

    adc_reader_value_callback_t callback;
    void *callback_context;

    TaskHandle_t task_handle;
    bool initialized;
    char log_tag[25];
};


// Funzione helper per la calibrazione (adattata dai tuoi file)
static bool adc_calibration_init_internal(adc_unit_t unit, adc_atten_t atten, adc_bitwidth_t bitwidth, adc_cali_handle_t *out_handle, const char* log_tag) {
    *out_handle = NULL;
    adc_cali_curve_fitting_config_t cali_config = {
        .unit_id = unit,
        .atten = atten,
        .bitwidth = bitwidth,
    };
    esp_err_t ret = adc_cali_create_scheme_curve_fitting(&cali_config, out_handle);
    if (ret == ESP_OK) {
        ESP_LOGI(log_tag, "Calibrazione ADC Curve Fitting creata.");
        return true;
    } else if (ret == ESP_ERR_NOT_SUPPORTED) {
        ESP_LOGW(log_tag, "Calibrazione Curve Fitting non supportata (u%d, att%d, bit%d)", unit, atten, bitwidth);
    } else {
        ESP_LOGE(log_tag, "Creazione schema calibrazione Curve Fitting fallita: %s (0x%x)", esp_err_to_name(ret), ret);
    }
    return false;
}

// Task generico di lettura/simulazione
static void adc_reader_task(void *pvParameters) {
    adc_reader_handle_t instance = (adc_reader_handle_t)pvParameters;
    ESP_LOGI(instance->log_tag, "Task AVVIATO (Simulato: %s)", instance->simulate_data ? "SI" : "NO");

    // VARIABILE 'adc_raw_reading_for_log' RIMOSSA QUI

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(instance->read_interval_ms));

        int current_voltage_mv = 0;

        if (instance->simulate_data) {
            if (instance->sim_adc_voltage_mv_max >= instance->sim_adc_voltage_mv_min) {
                 float random_factor = (float)esp_random() / (float)UINT32_MAX;
                 current_voltage_mv = instance->sim_adc_voltage_mv_min +
                                     (int)(random_factor * (instance->sim_adc_voltage_mv_max - instance->sim_adc_voltage_mv_min));
            } else {
                current_voltage_mv = instance->sim_adc_voltage_mv_min; // O valore di default se range non valido
            }
            ESP_LOGD(instance->log_tag, "[SIM] Valore simulato mV: %d", current_voltage_mv);

        } else {
            if (instance->adc_hw_handle) {
                int adc_raw = 0; // Questa variabile è USATA
                esp_err_t read_err = adc_oneshot_read(instance->adc_hw_handle, instance->channel, &adc_raw);
                // ASSEGNAZIONE A 'adc_raw_reading_for_log' RIMOSSA QUI

                if (read_err == ESP_OK) {
                    ESP_LOGD(instance->log_tag, "Lettura ADC raw: %d", adc_raw); // Usa correttamente adc_raw
                    if (instance->calibrated && instance->adc_cali_hw_handle) {
                        esp_err_t cali_err = adc_cali_raw_to_voltage(instance->adc_cali_hw_handle, adc_raw, &current_voltage_mv);
                        if (cali_err != ESP_OK) {
                            ESP_LOGW(instance->log_tag, "Conversione raw->voltage con calibrazione fallita (err: %s). Raw: %d", esp_err_to_name(cali_err), adc_raw);
                            // Fallback o gestione errore, per ora 0 mV
                            current_voltage_mv = 0; // O una stima grezza se preferito
                        }
                    } else {
                        ESP_LOGW(instance->log_tag, "ADC non calibrato, restituendo raw come mV (non accurato!). Raw: %d", adc_raw);
                        // Questo è un fallback molto grezzo e probabilmente non ciò che vuoi per valori reali.
                        // Una stima basata sull'attenuazione sarebbe meglio, ma complessa da generalizzare qui.
                        // Idealmente, la calibrazione dovrebbe sempre funzionare o la lettura fallire.
                        current_voltage_mv = adc_raw; // Esempio: da rivedere per una stima migliore se non calibrato
                    }
                } else {
                    ESP_LOGE(instance->log_tag, "Errore lettura ADC: %s", esp_err_to_name(read_err));
                    // Mantenere il valore precedente o segnalare errore? Per ora non si aggiorna.
                    // Potresti voler passare un valore speciale alla callback o non chiamarla.
                    continue; // Salta la callback se la lettura fallisce
                }
            } else {
                ESP_LOGE(instance->log_tag, "Handle ADC hardware non valido.");
                continue; // Salta la callback
            }
        }

        // Notifica il valore al modulo sensore specifico
        if (instance->callback) {
            instance->callback(instance, current_voltage_mv, instance->callback_context);
        }
        ESP_LOGD(instance->log_tag, "Valore notificato (mV): %d", current_voltage_mv);
    }
}

esp_err_t adc_reader_init(const adc_reader_config_t *config, adc_reader_handle_t *out_handle) {
    if (!config || !out_handle || !config->callback) {
        return ESP_ERR_INVALID_ARG;
    }

    adc_reader_handle_t instance = (adc_reader_handle_t)calloc(1, sizeof(struct adc_reader_instance_s));
    if (!instance) {
        return ESP_ERR_NO_MEM;
    }

    // Copia configurazione
    instance->unit = config->unit;
    instance->channel = config->channel;
    instance->atten = config->atten;
    instance->bitwidth = config->bitwidth; // Memorizza il bitwidth
    instance->read_interval_ms = config->read_interval_ms > 0 ? config->read_interval_ms : 1000; // Min 1 sec
    instance->simulate_data = config->simulate_data;
    instance->sim_adc_voltage_mv_min = config->sim_adc_voltage_mv_min;
    instance->sim_adc_voltage_mv_max = config->sim_adc_voltage_mv_max;
    instance->callback = config->callback;
    instance->callback_context = config->callback_context;

    snprintf(instance->log_tag, sizeof(instance->log_tag), "adc_rdr_%s", config->log_tag_prefix ? config->log_tag_prefix : "GEN");

    ESP_LOGI(instance->log_tag, "Inizializzazione...");

    if (!instance->simulate_data) {
        adc_oneshot_unit_init_cfg_t init_config = {
            .unit_id = instance->unit,
            .ulp_mode = ADC_ULP_MODE_DISABLE,
        };
        esp_err_t ret = adc_oneshot_new_unit(&init_config, &instance->adc_hw_handle);
        if (ret != ESP_OK) {
            ESP_LOGE(instance->log_tag, "Creazione unità ADC fallita: %s", esp_err_to_name(ret));
            free(instance);
            return ret;
        }

        adc_oneshot_chan_cfg_t chan_config = {
            .bitwidth = instance->bitwidth,
            .atten = instance->atten,
        };
        ret = adc_oneshot_config_channel(instance->adc_hw_handle, instance->channel, &chan_config);
        if (ret != ESP_OK) {
            ESP_LOGE(instance->log_tag, "Config canale ADC fallita: %s", esp_err_to_name(ret));
            adc_oneshot_del_unit(instance->adc_hw_handle);
            free(instance);
            return ret;
        }

        instance->calibrated = adc_calibration_init_internal(instance->unit, instance->atten, instance->bitwidth, &instance->adc_cali_hw_handle, instance->log_tag);
        if (instance->calibrated) {
            ESP_LOGI(instance->log_tag, "Calibrazione ADC inizializzata.");
        } else {
            ESP_LOGW(instance->log_tag, "Calibrazione ADC fallita o non supportata. Letture meno precise.");
            // Continua senza calibrazione se fallisce ma non è un errore fatale per l'init.
        }
    } else {
        ESP_LOGI(instance->log_tag, "Modalità simulazione attiva, init ADC HW saltata.");
    }

    char task_name[configMAX_TASK_NAME_LEN];
    snprintf(task_name, sizeof(task_name), "adc_%s_task", config->log_tag_prefix ? config->log_tag_prefix : "gen");

    BaseType_t task_created = xTaskCreate(adc_reader_task,
                                          task_name,
                                          3072, // Stack size
                                          instance, // Parametro del task
                                          5,        // Priorità
                                          &instance->task_handle);

    if (task_created != pdPASS) {
        ESP_LOGE(instance->log_tag, "Impossibile creare task lettore ADC.");
        if (!instance->simulate_data) {
            if (instance->adc_cali_hw_handle) {
                adc_cali_delete_scheme_curve_fitting(instance->adc_cali_hw_handle);
            }
            if (instance->adc_hw_handle) {
                adc_oneshot_del_unit(instance->adc_hw_handle);
            }
        }
        free(instance);
        return ESP_ERR_NO_MEM;
    }

    instance->initialized = true;
    *out_handle = instance;
    ESP_LOGI(instance->log_tag, "Lettore ADC inizializzato con successo.");
    return ESP_OK;
}

void adc_reader_deinit(adc_reader_handle_t handle) {
    if (!handle || !handle->initialized) {
        return;
    }
    ESP_LOGI(handle->log_tag, "De-inizializzazione...");

    if (handle->task_handle) {
        vTaskDelete(handle->task_handle);
        handle->task_handle = NULL;
    }

    if (!handle->simulate_data) {
        if (handle->adc_cali_hw_handle) {
            adc_cali_delete_scheme_curve_fitting(handle->adc_cali_hw_handle);
            handle->adc_cali_hw_handle = NULL;
        }
        if (handle->adc_hw_handle) {
            adc_oneshot_del_unit(handle->adc_hw_handle);
            handle->adc_hw_handle = NULL;
        }
    }
    handle->calibrated = false;
    handle->initialized = false;
    ESP_LOGI(handle->log_tag, "Lettore ADC de-inizializzato.");
    free(handle);
}

bool adc_reader_is_simulating(adc_reader_handle_t handle) {
    if (handle && handle->initialized) {
        return handle->simulate_data;
    }
    return false; // O un valore di default/errore
}