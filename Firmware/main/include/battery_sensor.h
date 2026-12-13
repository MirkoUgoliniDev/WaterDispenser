
#ifndef BATTERY_SENSOR_H
#define BATTERY_SENSOR_H

#include "esp_err.h"
#include <stdbool.h>
#include "esp_adc/adc_oneshot.h" 

// **********************************************************************************
// *** PARAMETRI DI CONFIGURAZIONE DI DEFAULT DEL MODULO SENSORE BATTERIA ***
// **********************************************************************************

#define DEFAULT_BATTERY_ADC_UNIT       (ADC_UNIT_1)
#define DEFAULT_BATTERY_ADC_ATTEN      (ADC_ATTEN_DB_12)
#define DEFAULT_BATTERY_ADC_BITWIDTH   (ADC_BITWIDTH_DEFAULT)

#define DEFAULT_BATTERY_VOLTAGE_MV_MIN (3000)  // Tensione REALE batteria per 0%
#define DEFAULT_BATTERY_VOLTAGE_MV_MAX (4200) // Tensione REALE batteria per 100%
#define DEFAULT_BATTERY_VOLTAGE_DIVIDER_FACTOR (2.0f)

#define DEFAULT_BATTERY_READ_INTERVAL_MS (60000)
#define DEFAULT_BATTERY_SIMULATE_DATA    (false)
// **********************************************************************************


/**
 * @brief Inizializza il modulo sensore batteria.
 *
 * Utilizza i parametri di default definiti sopra se i corrispondenti argomenti sono impostati
 * a valori "speciali" (es. 0 per intervallo, -1 per tensioni, fattore partitore <= 0).
 * Oppure puoi passare direttamente i valori desiderati.
 *
 * @param adc_channel Canale ADC per il sensore batteria.
 * @param atten Attenuazione ADC.
 * @param voltage_divider_factor Fattore del partitore di tensione (es. 2.0 se V_adc = V_bat / 2).
 * @param min_battery_voltage_mv Tensione della batteria (reale, non al pin ADC) in mV per 0%.
 * @param max_battery_voltage_mv Tensione della batteria (reale, non al pin ADC) in mV per 100%.
 * @param read_interval_ms Intervallo di lettura in millisecondi.
 * @param simulate_data true per usare dati simulati, false per lettura reale.
 * @return ESP_OK in caso di successo, altrimenti un codice di errore.
 */
esp_err_t battery_sensor_init_and_start(
    adc_channel_t adc_channel,          // Specifico per questo sensore
    adc_atten_t atten,                  // Specifico per questo sensore
    float voltage_divider_factor,
    int min_battery_voltage_mv,
    int max_battery_voltage_mv,
    uint32_t read_interval_ms,
    bool simulate_data
);


/**
 * Value returned by the percentage getters while no valid sample is available (module not
 * initialized, first sample not taken yet, mutex timeout). 0xFF is also the ZCL "invalid"
 * value of BatteryPercentageRemaining, so it can be passed to Zigbee unchanged.
 */
#define BATTERY_PERCENTAGE_UNKNOWN (0xFF)

/** Battery voltage in volts, or NAN when no valid sample is available. */
float battery_sensor_get_voltage_V(void);
/** Battery charge 0..100 %, or BATTERY_PERCENTAGE_UNKNOWN. */
uint8_t battery_sensor_get_percentage(void);
/** Battery charge in ZCL units 0..200 (0.5 % steps), or BATTERY_PERCENTAGE_UNKNOWN. */
uint8_t battery_sensor_get_zigbee_percentage(void);
void battery_sensor_deinit(void);


#endif // BATTERY_SENSOR_H