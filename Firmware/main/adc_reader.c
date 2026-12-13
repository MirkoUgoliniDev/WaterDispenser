#include "adc_reader.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_check.h"
#include "soc/soc_caps.h"
#include <string.h>
#include <limits.h>
#include <inttypes.h>

// ---------------------------------------------------------------------------------------
// Shared ADC units
// ---------------------------------------------------------------------------------------
// A oneshot ADC unit can be claimed only once: a second adc_oneshot_new_unit() on ADC1 fails
// with ESP_ERR_NOT_FOUND ("adc1 is already in use"). Pressure and battery both sit on ADC1,
// so the unit handle is owned here and shared by reference count. adc_oneshot_read() and
// adc_oneshot_config_channel() are documented as thread-safe; concurrent reads are serialized
// by adc_unit_read() below.
typedef struct {
    adc_oneshot_unit_handle_t handle;
    uint32_t refcount;
} shared_adc_unit_t;

static shared_adc_unit_t s_units[SOC_ADC_PERIPH_NUM];

// Guards s_units and serializes adc_oneshot_read() on a shared unit (see adc_unit_read()).
// Created lazily by the first adc_reader_init(). Constraint: adc_reader_init() is called only
// from app_main (one task), so the lazy creation cannot race.
static StaticSemaphore_t s_units_mutex_buf;
static SemaphoreHandle_t s_units_mutex = NULL;

static SemaphoreHandle_t units_mutex(void) {
    if (s_units_mutex == NULL) {
        s_units_mutex = xSemaphoreCreateMutexStatic(&s_units_mutex_buf);
    }
    return s_units_mutex;
}

// adc_oneshot_read() does not wait for a busy unit: if another task is converting on the same
// unit it returns ESP_ERR_TIMEOUT immediately (adc_lock_try_acquire in esp_adc). Readers that
// share ADC1 therefore take this mutex so that neither of them loses a sample.
static esp_err_t adc_unit_read(adc_oneshot_unit_handle_t handle, adc_channel_t channel, int *out_raw) {
    xSemaphoreTake(s_units_mutex, portMAX_DELAY);
    esp_err_t err = adc_oneshot_read(handle, channel, out_raw);
    xSemaphoreGive(s_units_mutex);
    return err;
}

// Returns the handle of `unit`, creating it on first use. Pair with adc_unit_release().
static esp_err_t adc_unit_acquire(adc_unit_t unit, adc_oneshot_unit_handle_t *out_handle) {
    if ((int)unit < 0 || (int)unit >= SOC_ADC_PERIPH_NUM) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t ret = ESP_OK;
    SemaphoreHandle_t m = units_mutex();
    xSemaphoreTake(m, portMAX_DELAY);
    if (s_units[unit].refcount == 0) {
        adc_oneshot_unit_init_cfg_t init_config = {
            .unit_id = unit,
            .ulp_mode = ADC_ULP_MODE_DISABLE,
        };
        ret = adc_oneshot_new_unit(&init_config, &s_units[unit].handle);
    }
    if (ret == ESP_OK) {
        s_units[unit].refcount++;
        *out_handle = s_units[unit].handle;
    }
    xSemaphoreGive(m);
    return ret;
}

// Drops one reference; the unit is deleted when the last user releases it.
static void adc_unit_release(adc_unit_t unit) {
    if ((int)unit < 0 || (int)unit >= SOC_ADC_PERIPH_NUM) {
        return;
    }
    SemaphoreHandle_t m = units_mutex();
    xSemaphoreTake(m, portMAX_DELAY);
    if (s_units[unit].refcount > 0 && --s_units[unit].refcount == 0) {
        adc_oneshot_del_unit(s_units[unit].handle);
        s_units[unit].handle = NULL;
    }
    xSemaphoreGive(m);
}

// Rough full-scale input voltage (mV) per attenuation on ESP32-C6, used only when no
// calibration scheme is available. Values from the ESP32-C6 datasheet ADC range table.
static int adc_uncalibrated_full_scale_mv(adc_atten_t atten) {
    switch (atten) {
        case ADC_ATTEN_DB_0:   return 1000;
        case ADC_ATTEN_DB_2_5: return 1300;
        case ADC_ATTEN_DB_6:   return 1900;
        default:               return 3300; // ADC_ATTEN_DB_12
    }
}


// Definizione della struttura dell'istanza (non più opaca qui)
struct adc_reader_instance_s {
    adc_unit_t unit;
    adc_channel_t channel;
    adc_atten_t atten;
    adc_bitwidth_t bitwidth;
    adc_oneshot_unit_handle_t adc_hw_handle;     // Shared unit handle, borrowed via adc_unit_acquire()
    bool unit_acquired;                          // true while this instance holds a unit reference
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

    // Read first, then wait: sensors get a valid value right after start-up instead of
    // after a full interval (60 s for the battery).
    uint32_t consecutive_errors = 0;
    for (bool first = true; ; first = false) {
        if (!first) {
            vTaskDelay(pdMS_TO_TICKS(instance->read_interval_ms));
        }
        // After too many failed reads in a row, tell the sensor module once that its last value
        // is no longer trustworthy (the coordinator then sees "invalid" instead of a stale value).
        if (consecutive_errors == ADC_READER_MAX_CONSECUTIVE_ERRORS && instance->callback) {
            ESP_LOGE(instance->log_tag, "%" PRIu32 " letture consecutive fallite: valore marcato non valido", consecutive_errors);
            instance->callback(instance, ADC_READER_VOLTAGE_INVALID, instance->callback_context);
        }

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
                esp_err_t read_err = adc_unit_read(instance->adc_hw_handle, instance->channel, &adc_raw);
                // ASSEGNAZIONE A 'adc_raw_reading_for_log' RIMOSSA QUI

                if (read_err == ESP_OK) {
                    ESP_LOGD(instance->log_tag, "Lettura ADC raw: %d", adc_raw); // Usa correttamente adc_raw
                    if (instance->calibrated && instance->adc_cali_hw_handle) {
                        esp_err_t cali_err = adc_cali_raw_to_voltage(instance->adc_cali_hw_handle, adc_raw, &current_voltage_mv);
                        if (cali_err != ESP_OK) {
                            // Skip the sample instead of reporting a fake 0 mV.
                            ESP_LOGW(instance->log_tag, "Conversione raw->voltage con calibrazione fallita (err: %s). Raw: %d", esp_err_to_name(cali_err), adc_raw);
                            consecutive_errors++;
                            continue;
                        }
                    } else {
                        // No calibration scheme: linear estimate from the nominal full-scale
                        // range. Accuracy is a few percent; good enough to stay usable.
                        // ADC_BITWIDTH_DEFAULT (0) means the maximum width supported by the chip.
                        const int bits = (instance->bitwidth == ADC_BITWIDTH_DEFAULT) ? SOC_ADC_RTC_MAX_BITWIDTH : (int)instance->bitwidth;
                        const int max_raw = (1 << bits) - 1;
                        current_voltage_mv = (adc_raw * adc_uncalibrated_full_scale_mv(instance->atten)) / max_raw;
                        ESP_LOGD(instance->log_tag, "ADC non calibrato, stima lineare: raw %d -> %d mV", adc_raw, current_voltage_mv);
                    }
                } else {
                    ESP_LOGE(instance->log_tag, "Errore lettura ADC: %s", esp_err_to_name(read_err));
                    // Mantenere il valore precedente o segnalare errore? Per ora non si aggiorna.
                    // Potresti voler passare un valore speciale alla callback o non chiamarla.
                    consecutive_errors++;
                    continue; // Salta la callback se la lettura fallisce
                }
            } else {
                ESP_LOGE(instance->log_tag, "Handle ADC hardware non valido.");
                consecutive_errors++;
                continue; // Salta la callback
            }
        }

        consecutive_errors = 0;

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

    esp_err_t ret = ESP_OK;

    if (!instance->simulate_data) {
        ESP_GOTO_ON_ERROR(adc_unit_acquire(instance->unit, &instance->adc_hw_handle), err,
                          instance->log_tag, "Acquisizione unità ADC%d fallita", instance->unit + 1);
        instance->unit_acquired = true;

        adc_oneshot_chan_cfg_t chan_config = {
            .bitwidth = instance->bitwidth,
            .atten = instance->atten,
        };
        ESP_GOTO_ON_ERROR(adc_oneshot_config_channel(instance->adc_hw_handle, instance->channel, &chan_config), err,
                          instance->log_tag, "Config canale ADC fallita");

        // Missing calibration is not fatal: the task falls back to a linear estimate.
        instance->calibrated = adc_calibration_init_internal(instance->unit, instance->atten, instance->bitwidth, &instance->adc_cali_hw_handle, instance->log_tag);
        if (!instance->calibrated) {
            ESP_LOGW(instance->log_tag, "Calibrazione ADC fallita o non supportata. Letture meno precise.");
        }
    } else {
        ESP_LOGI(instance->log_tag, "Modalità simulazione attiva, init ADC HW saltata.");
    }

    char task_name[configMAX_TASK_NAME_LEN];
    snprintf(task_name, sizeof(task_name), "adc_%s_task", config->log_tag_prefix ? config->log_tag_prefix : "gen");

    // The task may call the callback immediately (first read is not delayed), so every
    // field it uses must be set before this point.
    instance->initialized = true;
    ESP_GOTO_ON_FALSE(xTaskCreate(adc_reader_task, task_name, 3072, instance, 5, &instance->task_handle) == pdPASS,
                      ESP_ERR_NO_MEM, err, instance->log_tag, "Impossibile creare task lettore ADC.");

    *out_handle = instance;
    ESP_LOGI(instance->log_tag, "Lettore ADC inizializzato con successo.");
    return ESP_OK;

err:
    // Single rollback path, reverse order of acquisition.
    if (instance->adc_cali_hw_handle) {
        adc_cali_delete_scheme_curve_fitting(instance->adc_cali_hw_handle);
    }
    if (instance->unit_acquired) {
        adc_unit_release(instance->unit);
    }
    free(instance);
    return ret;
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
        if (handle->unit_acquired) {
            adc_unit_release(handle->unit);   // shared unit: deleted only by the last user
            handle->unit_acquired = false;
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