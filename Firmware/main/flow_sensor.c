#include "flow_sensor.h"     
#include "config.h"  
#include <stdatomic.h>       
#include <inttypes.h>        
#include "esp_random.h"
#include "esp_system.h"      
#include "driver/gpio.h"     
#include "esp_log.h"       
#include <math.h>

// Includi FreeRTOS.h PRIMA di qualsiasi altro header specifico di FreeRTOS
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"    
#include "freertos/semphr.h"  


// --- Costanti e Definizioni Statiche ---
static const char *TAG = "flow_sensor_module";

// 3 KB: the task logs floats ("%.2f"), and newlib float formatting needs ~1.5 KB of stack.
#define FLOW_SENSOR_TASK_STACK_SIZE 3072
#define FLOW_SENSOR_TASK_PRIORITY   5

// --- Variabili Statiche del Modulo ---
static atomic_uint      s_pulse_count = 0;
static float            s_k_factor_pulses_per_liter = 0.0f;
static gpio_num_t       s_sensor_pin = GPIO_NUM_NC;
static uint32_t         s_calculation_interval_ms = 1000;
static bool             s_simulate_data = false; // Flag per la modalità di simulazione

static float            s_current_flow_rate_L_min = 0.0f;
static float            s_total_liters_measured = 0.0f;

static TaskHandle_t     s_flow_sensor_task_handle = NULL;
static SemaphoreHandle_t s_data_mutex = NULL;
static bool             s_is_initialized = false;

// --- Interrupt Service Routine (ISR) ---
// Questa ISR viene usata solo se s_simulate_data è false.
static void IRAM_ATTR gpio_isr_handler(void *arg) {
    if (!s_simulate_data) { // Ulteriore controllo, anche se l'handler non dovrebbe essere aggiunto in sim mode
        atomic_fetch_add(&s_pulse_count, 1);
    }
}

// --- Task per il Calcolo Periodico del Flusso ---
static void flow_sensor_task(void *pvParameters) {
    if (s_simulate_data) {
        ESP_LOGI(TAG, "Task sensore di flusso avviato in MODALITA' SIMULAZIONE.");
        // esp_random() è già seedato automaticamente all'avvio.
    } else {
        ESP_LOGI(TAG, "Task sensore di flusso avviato in MODALITA' REALE. Pin: GPIO%d, K-Factor: %.2f, Intervallo: %"PRIu32" ms",
                 s_sensor_pin, s_k_factor_pulses_per_liter, s_calculation_interval_ms);
    }

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(s_calculation_interval_ms));

        uint32_t current_interval_pulses = 0;

        if (s_simulate_data) {
            // Genera un numero random di impulsi.
            // Esempio: simula un flusso fino a circa 60-70 L/min con K=72 pulses/L
            // 70 L/min = 1.16 L/s => 1.16 * 72 = ~84 impulsi/secondo (se intervallo = 1s)
            // Se l'intervallo è diverso da 1s, dobbiamo scalare il massimo di impulsi simulati.
            // Per semplicità, simuliamo un numero di impulsi per l'intervallo dato.
            // Max impulsi simulati per intervallo (es. 0-80 se intervallo è 1s)
            // Adegua MAX_SIMULATED_PULSES_PER_INTERVAL se necessario
            const uint32_t MAX_SIMULATED_PULSES_PER_INTERVAL = 80; // Ad es. per K=72, e intervallo 1s, max ~66L/min
            current_interval_pulses = esp_random() % (MAX_SIMULATED_PULSES_PER_INTERVAL + 1); // da 0 a MAX_SIMULATED_PULSES_PER_INTERVAL
            ESP_LOGD(TAG, "Simulati %" PRIu32 " impulsi", current_interval_pulses);
        } else {
            current_interval_pulses = atomic_exchange(&s_pulse_count, 0);
        }

        float flow_rate_L_per_min = 0.0f;
        if (s_k_factor_pulses_per_liter > 0.0001f && s_calculation_interval_ms > 0) {
            flow_rate_L_per_min = ((float)current_interval_pulses / s_k_factor_pulses_per_liter) * (60000.0f / (float)s_calculation_interval_ms);
        }

        float liters_this_interval = 0.0f;
        if (s_k_factor_pulses_per_liter > 0.0001f) {
            liters_this_interval = (float)current_interval_pulses / s_k_factor_pulses_per_liter;
        }

        // Copy the total while holding the mutex: flow_sensor_reset_total_liters() may change
        // it from another task, so it must not be read again for the log below.
        float total_liters = 0.0f;
        if (xSemaphoreTake(s_data_mutex, portMAX_DELAY) == pdTRUE) {
            s_current_flow_rate_L_min = flow_rate_L_per_min;
            s_total_liters_measured += liters_this_interval;
            total_liters = s_total_liters_measured;
            xSemaphoreGive(s_data_mutex);
        }

        if (s_simulate_data) {
            ESP_LOGI(TAG, "[SIMULATO] Impulsi: %" PRIu32 ", Flusso: %.2f L/min, Totale: %.2f L",
                     current_interval_pulses, flow_rate_L_per_min, total_liters);
        } else {
            ESP_LOGD(TAG, "[REALE] Impulsi: %" PRIu32 ", Flusso: %.2f L/min, Totale: %.2f L",
                     current_interval_pulses, flow_rate_L_per_min, total_liters);
        }
    }
}

// --- Funzioni Pubbliche ---
esp_err_t flow_sensor_init_and_start(
    gpio_num_t sensor_pin,
    float k_factor_pulses_per_liter,
    uint32_t calculation_interval_ms,
    bool simulate_data) {

    if (s_is_initialized) {
        ESP_LOGW(TAG, "Modulo sensore di flusso già inizializzato.");
        return ESP_OK;
    }

    // Validazione parametri comuni
    if (k_factor_pulses_per_liter <= 0.0001f) {
        ESP_LOGE(TAG, "K-factor non valido: %.4f", k_factor_pulses_per_liter);
        return ESP_ERR_INVALID_ARG;
    }
    if (calculation_interval_ms == 0) {
        ESP_LOGE(TAG, "Intervallo di calcolo non può essere zero.");
        return ESP_ERR_INVALID_ARG;
    }

    // Validazione pin solo se non siamo in modalità simulazione
    if (!simulate_data && !GPIO_IS_VALID_GPIO(sensor_pin)) {
        ESP_LOGE(TAG, "Pin GPIO %d non valido per la modalità reale.", sensor_pin);
        return ESP_ERR_INVALID_ARG;
    }

    // Memorizza i parametri
    s_simulate_data = simulate_data;
    s_sensor_pin = simulate_data ? GPIO_NUM_NC : sensor_pin; // Memorizza NC se simulato
    s_k_factor_pulses_per_liter = k_factor_pulses_per_liter;
    s_calculation_interval_ms = calculation_interval_ms;

    atomic_store(&s_pulse_count, 0);
    s_current_flow_rate_L_min = 0.0f;
    s_total_liters_measured = 0.0f;

    s_data_mutex = xSemaphoreCreateMutex();
    if (s_data_mutex == NULL) {
        ESP_LOGE(TAG, "Impossibile creare il mutex.");
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = ESP_OK;

    if (!s_simulate_data) {
        // Inizializzazione GPIO e ISR solo se in modalità reale
        ESP_LOGI(TAG, "Inizializzazione GPIO per modalità reale sul pin GPIO%d.", s_sensor_pin);
        gpio_config_t io_conf = {
            .intr_type = GPIO_INTR_NEGEDGE,
            .pin_bit_mask = (1ULL << s_sensor_pin),
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = GPIO_PULLUP_ENABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
        };
        err = gpio_config(&io_conf);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Errore configurazione GPIO %d: %s", s_sensor_pin, esp_err_to_name(err));
            vSemaphoreDelete(s_data_mutex); s_data_mutex = NULL;
            return err;
        }

        err = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
            ESP_LOGE(TAG, "Errore installazione servizio ISR GPIO: %s", esp_err_to_name(err));
            vSemaphoreDelete(s_data_mutex); s_data_mutex = NULL;
            gpio_reset_pin(s_sensor_pin);
            return err;
        }
        if (err == ESP_ERR_INVALID_STATE) {
            ESP_LOGW(TAG, "Servizio ISR GPIO già installato.");
        }

        err = gpio_isr_handler_add(s_sensor_pin, gpio_isr_handler, (void *)s_sensor_pin);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Errore aggiunta handler ISR per GPIO %d: %s", s_sensor_pin, esp_err_to_name(err));
            vSemaphoreDelete(s_data_mutex); s_data_mutex = NULL;
            gpio_reset_pin(s_sensor_pin);
            // Non disinstallare il servizio ISR qui
            return err;
        }
    } else {
        ESP_LOGI(TAG, "Modalità simulazione attiva, inizializzazione GPIO saltata.");
    }

    BaseType_t task_created = xTaskCreate(flow_sensor_task,
                                          "flow_sensor_task",
                                          FLOW_SENSOR_TASK_STACK_SIZE,
                                          NULL,
                                          FLOW_SENSOR_TASK_PRIORITY,
                                          &s_flow_sensor_task_handle);

    if (task_created != pdPASS) {
        ESP_LOGE(TAG, "Impossibile creare il task del sensore di flusso.");
        if (!s_simulate_data && GPIO_IS_VALID_GPIO(s_sensor_pin)) { // Pulisci GPIO solo se era stato configurato
            gpio_isr_handler_remove(s_sensor_pin);
            gpio_reset_pin(s_sensor_pin);
        }
        vSemaphoreDelete(s_data_mutex); s_data_mutex = NULL;
        return ESP_ERR_NO_MEM;
    }

    s_is_initialized = true;
    if (s_simulate_data) {
        ESP_LOGI(TAG, "Modulo sensore di flusso INIZIALIZZATO IN MODALITA' SIMULAZIONE.");
    } else {
        ESP_LOGI(TAG, "Modulo sensore di flusso INIZIALIZZATO IN MODALITA' REALE.");
    }
    return ESP_OK;
}


void flow_sensor_deinit(void) {
    if (!s_is_initialized) {
        ESP_LOGI(TAG, "Modulo sensore di flusso non inizializzato o già de-inizializzato.");
        return;
    }
    ESP_LOGI(TAG, "De-inizializzazione modulo sensore di flusso...");

    if (s_flow_sensor_task_handle != NULL) {
        vTaskDelete(s_flow_sensor_task_handle);
        s_flow_sensor_task_handle = NULL;
        ESP_LOGI(TAG, "Task del sensore di flusso fermato.");
    }

    // De-inizializza GPIO solo se non eravamo in modalità simulazione e il pin era valido
    if (!s_simulate_data && s_sensor_pin != GPIO_NUM_NC && GPIO_IS_VALID_GPIO(s_sensor_pin)) {
        esp_err_t err = gpio_isr_handler_remove(s_sensor_pin);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "Handler ISR rimosso dal pin GPIO%d.", s_sensor_pin);
        } else {
            ESP_LOGW(TAG, "Attenzione/Errore durante la rimozione dell'handler ISR dal pin GPIO%d: %s", s_sensor_pin, esp_err_to_name(err));
        }
        gpio_reset_pin(s_sensor_pin);
        ESP_LOGI(TAG, "Pin GPIO%d resettato.", s_sensor_pin);
    }

    // La disinstallazione del servizio ISR globale va gestita con cautela come prima...

    if (s_data_mutex != NULL) {
        vSemaphoreDelete(s_data_mutex);
        s_data_mutex = NULL;
        ESP_LOGI(TAG, "Mutex dei dati eliminato.");
    }

    s_is_initialized = false;
    s_sensor_pin = GPIO_NUM_NC;
    s_k_factor_pulses_per_liter = 0.0f;
    s_calculation_interval_ms = 1000;
    s_simulate_data = false; // Resetta al default
    atomic_store(&s_pulse_count, 0);
    s_current_flow_rate_L_min = 0.0f;
    s_total_liters_measured = 0.0f;
    ESP_LOGI(TAG, "Modulo sensore di flusso de-inizializzato.");
}

// Le funzioni flow_sensor_get_flow_rate_L_per_min, flow_sensor_get_total_liters_measured,
// e flow_sensor_reset_total_liters rimangono invariate rispetto alla versione precedente
// (quella con i parametri passati all'init).
// Assicurati che siano presenti nel tuo file.

// Returns NAN when the module is not initialized or the mutex times out, so the caller can
// tell "no data" from a real 0 L/min (the Zigbee side maps NAN to the ZCL invalid value).
float flow_sensor_get_flow_rate_L_per_min(void) {
    if (!s_is_initialized || s_data_mutex == NULL) {
        return NAN;
    }
    float rate = NAN;
    if (xSemaphoreTake(s_data_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        rate = s_current_flow_rate_L_min;
        xSemaphoreGive(s_data_mutex);
    } else {
        ESP_LOGE(TAG, "Timeout acquisizione mutex in get_flow_rate!");
    }
    return rate;
}

float flow_sensor_get_total_liters_measured(void) {
    if (!s_is_initialized || s_data_mutex == NULL) {
        ESP_LOGW(TAG, "Modulo non initializzato, restituisco 0.0 L totali.");
        return 0.0f;
    }
    float total = 0.0f;
    if (xSemaphoreTake(s_data_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        total = s_total_liters_measured;
        xSemaphoreGive(s_data_mutex);
    } else {
        ESP_LOGE(TAG, "Timeout acquisizione mutex in get_total_liters!");
    }
    return total;
}

void flow_sensor_reset_total_liters(void) {
    if (!s_is_initialized || s_data_mutex == NULL) {
         ESP_LOGW(TAG, "Modulo non initializzato, impossibile resettare i litri.");
        return;
    }
    if (xSemaphoreTake(s_data_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_total_liters_measured = 0.0f;
        xSemaphoreGive(s_data_mutex);
        ESP_LOGI(TAG, "Contatore litri totali resettato.");
    } else {
        ESP_LOGE(TAG, "Timeout acquisizione mutex in reset_total_liters!");
    }
}