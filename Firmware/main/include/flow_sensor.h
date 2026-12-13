#ifndef FLOW_SENSOR_H
#define FLOW_SENSOR_H

#include "driver/gpio.h" // Per gpio_num_t
#include "esp_err.h"     // Per esp_err_t
#include <stdbool.h>     // Per il tipo bool

// *****************************************************************************
// *** PARAMETRI DI CONFIGURAZIONE DI DEFAULT DEL MODULO SENSORE DI FLUSSO ***
// *****************************************************************************

#define DEFAULT_K_FACTOR_PULSES_PER_LITER (72.0f)
#define DEFAULT_CALCULATION_INTERVAL_MS  (1000)

/**
 * @brief Modalità di default per la simulazione dei dati.
 * Impostare a true per usare dati simulati di default, false per dati reali dal sensore.
 * Questo può essere sovrascritto dal parametro passato a flow_sensor_init_and_start().
 */
#define DEFAULT_SIMULATE_DATA            (false)
// *****************************************************************************
// *** FINE DEI PARAMETRI DI CONFIGURAZIONE DI DEFAULT ***
// *****************************************************************************

/**
 * @brief Inizializza il modulo del sensore di flusso e avvia il task di misurazione.
 *
 * @param sensor_pin Il pin GPIO a cui è collegato il segnale del sensore.
 * IGNORATO se `simulate_data` è true.
 * @param k_factor_pulses_per_liter Il fattore K del sensore (impulsi per litro).
 * Usato anche in modalità simulazione per calcolare litri da impulsi simulati.
 * @param calculation_interval_ms Intervallo (in millisecondi) con cui il task interno
 * calcolerà e aggiornerà la portata e il volume.
 * @param simulate_data Se true, il modulo genererà dati di flusso random invece di leggere il sensore.
 * Se false, il modulo opererà con il sensore GPIO reale.
 * @return
 * - ESP_OK: Inizializzazione e avvio del task avvenuti con successo.
 * - ESP_ERR_INVALID_ARG: Se i parametri non sono validi.
 * - ESP_ERR_NO_MEM: Se non c'è abbastanza memoria per creare il task o il mutex.
 * - Altri errori ESP-IDF in caso di fallimento della configurazione GPIO/ISR (solo se simulate_data è false).
 */
esp_err_t flow_sensor_init_and_start(
    gpio_num_t sensor_pin,
    float k_factor_pulses_per_liter,
    uint32_t calculation_interval_ms,
    bool simulate_data // Nuovo parametro
);

// ... (il resto delle dichiarazioni delle funzioni rimane invariato) ...
/** Current flow in L/min, or NAN when no data is available (module not initialized, mutex timeout). */
float flow_sensor_get_flow_rate_L_per_min(void);
float flow_sensor_get_total_liters_measured(void);
void flow_sensor_reset_total_liters(void);
void flow_sensor_deinit(void);

#endif // FLOW_SENSOR_H