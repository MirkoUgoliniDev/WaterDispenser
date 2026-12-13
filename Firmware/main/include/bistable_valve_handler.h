#ifndef BISTABLE_VALVE_HANDLER_H
#define BISTABLE_VALVE_HANDLER_H

// Assumiamo che config.h (o main.h se config.h è incluso lì) 
// contenga le definizioni dei pin GPIO per i DRV8833.
// Se il tuo file di configurazione si chiama diversamente o è in un percorso specifico,
// adatta l'include. Se è in main/include/config.h, allora va bene così.
// Se i define sono in main.h, allora #include "main.h"

#include "config.h" 
#include "driver/gpio.h"
#include "esp_err.h"
#include <stdbool.h>

// Latching valve: S211-series bistable pulse valve, 4.5 V DC, coil 9 ohm +/-5 % at 20 C
// (about 0.5 A per pulse), rated pulse width 30 ms. A positive pulse opens, a negative one closes.
// The PCB supplies the coils from a 4.7 V boost (MT3608, enabled by nSLEEP), so the coil gets
// about 4.5 V whatever the battery voltage. 50 ms gives margin over the rated 30 ms.
#define VALVE_PULSE_DURATION_MS 50

// Safety floor: shorter pulses may not switch the latching valve reliably.
_Static_assert(VALVE_PULSE_DURATION_MS >= 30, "VALVE_PULSE_DURATION_MS must be >= 30 ms");

// Identificatori per le 5 valvole
typedef enum {
    VALVE_ID_1 = 0, // Corrisponde a DRV1_AIN1/AIN2
    VALVE_ID_2,     // Corrisponde a DRV1_BIN1/BIN2
    VALVE_ID_3,     // Corrisponde a DRV2_AIN1/AIN2
    VALVE_ID_4,     // Corrisponde a DRV2_BIN1/BIN2
    VALVE_ID_5,     // Corrisponde a DRV3_AIN1/AIN2
    VALVE_ID_COUNT  // Numero totale di valvole (utile per cicli e array)
} bistable_valve_id_t;

/**
 * @brief Inizializza i pin GPIO per il controllo delle elettrovalvole bistabili.
 * Configura i 10 pin di controllo (xIN1/xIN2 per 5 H-bridge) e
 * il pin nSLEEP comune come output.
 * Inizialmente, i driver DRV8833 vengono messi in modalità sleep (nSLEEP LOW),
 * e tutti i pin di controllo delle valvole vengono impostati a LOW (coast).
 *
 * @return ESP_OK se l'inizializzazione ha successo, altrimenti un codice di errore ESP-IDF.
 */
esp_err_t bistable_valve_handler_init(void);

// Driver enable/disable (nSLEEP) is internal to the module: it is only done inside
// bistable_valve_pulse() while holding the valve mutex, so a caller can never leave
// the DRV8833s awake or cut another valve's pulse short.

/**
 * @brief Imposta lo stato di una specifica elettrovalvola (aperta o chiusa).
 * Questa funzione gestisce l'attivazione dei driver (nSLEEP), l'invio dell'impulso
 * con la polarità corretta per l'azione desiderata, l'attesa per la durata dell'impulso,
 * e la successiva disattivazione dell'alimentazione alla bobina della valvola (coast).
 * Infine, rimette i driver in sleep.
 *
 * @param valve_id L'ID della valvola da controllare (da VALVE_ID_1 a VALVE_ID_5).
 * @param open_command true per inviare l'impulso di APERTURA, false per inviare l'impulso di CHIUSURA.
 * (Nota: la valvola è bistabile, questo invia solo l'impulso per cambiare stato).
 * @return ESP_OK se il comando è stato inviato con successo.
 * @return ESP_ERR_INVALID_ARG se valve_id non è valido.
 *
 * Thread-safe: pulses are serialized by an internal mutex because all DRV8833s share
 * one nSLEEP line. Blocks the caller for VALVE_PULSE_DURATION_MS plus up to one tick
 * (10 ms at CONFIG_FREERTOS_HZ=100) plus 1.5 ms driver wake-up time.
 */
esp_err_t bistable_valve_pulse(bistable_valve_id_t valve_id, bool open_command);


/**
 * @brief De-inizializza i GPIO usati dal valve handler (opzionale).
 * Potrebbe resettare i pin GPIO se necessario.
 */
void bistable_valve_handler_deinit(void); 

#endif // BISTABLE_VALVE_HANDLER_H
