#ifndef PRESSURE_SENSOR_H
#define PRESSURE_SENSOR_H

#include "esp_err.h"
#include <stdbool.h>
#include "esp_adc/adc_oneshot.h" 


// **********************************************************************************
// *** PARAMETRI DI CONFIGURAZIONE DI DEFAULT DEL MODULO SENSORE DI PRESSIONE ***
// **********************************************************************************
#define DEFAULT_PRESSURE_ADC_UNIT       (ADC_UNIT_1)
#define DEFAULT_PRESSURE_ADC_ATTEN      (ADC_ATTEN_DB_12) // Aggiornato
#define DEFAULT_PRESSURE_ADC_BITWIDTH   (ADC_BITWIDTH_DEFAULT)

// Tensioni MIN/MAX al pin ADC (NON la pressione reale del sensore)
#define DEFAULT_PRESSURE_VOLTAGE_MV_AT_ADC_MIN (500)  // 0.5V = 500mV
#define DEFAULT_PRESSURE_VOLTAGE_MV_AT_ADC_MAX (2500) // 2.5V = 2500mV

// Pressioni corrispondenti alle tensioni sopra
#define DEFAULT_PRESSURE_SENSOR_MIN_BAR (0.0f)
#define DEFAULT_PRESSURE_SENSOR_MAX_BAR (2.5f) // Esempio 0-2.5 bar

#define DEFAULT_PRESSURE_READ_INTERVAL_MS (5000)
#define DEFAULT_PRESSURE_SIMULATE_DATA   (false)
// **********************************************************************************

/**
 * @brief Inizializza il modulo sensore di pressione.
 *
 * @param adc_channel Canale ADC per il sensore di pressione.
 * @param atten Attenuazione ADC.
 * @param voltage_mv_at_adc_min Tensione (in mV) al PIN ADC corrispondente a pressure_min_bar.
 * @param voltage_mv_at_adc_max Tensione (in mV) al PIN ADC corrispondente a pressure_max_bar.
 * @param pressure_min_bar Pressione minima (in bar) che il sensore può leggere.
 * @param pressure_max_bar Pressione massima (in bar) che il sensore può leggere.
 * @param read_interval_ms Intervallo in ms per la lettura/calcolo della pressione.
 * @param simulate_data Se true, il modulo genererà dati di pressione random.
 * @return esp_err_t Stato dell'inizializzazione.
 */
esp_err_t pressure_sensor_init_and_start(
    adc_channel_t adc_channel,
    adc_atten_t atten,
    int voltage_mv_at_adc_min, // Tensione AL PIN ADC per min_bar
    int voltage_mv_at_adc_max, // Tensione AL PIN ADC per max_bar
    float pressure_min_bar,
    float pressure_max_bar,
    uint32_t read_interval_ms,
    bool simulate_data
);

/**
 * Last pressure in bar, or NAN when no valid sample is available (module not initialized,
 * first sample not taken yet, sensor voltage outside its span = faulty/unplugged sensor).
 */
float pressure_sensor_get_pressure_bar(void);
void pressure_sensor_deinit(void);

#endif // PRESSURE_SENSOR_H