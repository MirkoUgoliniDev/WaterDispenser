// adc_reader.h

// Guardia di inclusione: previene che il contenuto di questo file venga incluso più volte
// se questo file header viene referenziato da più punti nel progetto.
#ifndef ADC_READER_H  // Se ADC_READER_H non è ancora stato definito...
#define ADC_READER_H  // ...allora definiscilo ora.

// Inclusione di header di sistema/libreria necessari
#include "esp_err.h"             // Definisce il tipo 'esp_err_t' per i codici di errore standard di ESP-IDF.
#include <stdbool.h>            // Definisce il tipo 'bool' e i valori 'true'/'false'.
#include <stdint.h>
#include "esp_adc/adc_oneshot.h" // Include le definizioni per la modalità di lettura ADC "oneshot" (lettura singola su richiesta),
                                 // come 'adc_unit_t', 'adc_channel_t', 'adc_atten_t', 'adc_bitwidth_t'.
#include "esp_adc/adc_cali.h"    // Include le definizioni per le API di calibrazione dell'ADC, come 'adc_cali_handle_t'.

// --- DICHIARAZIONI DEI TIPI ---

/**
 * @brief Handle opaco per un'istanza del lettore ADC.
 * "Opaco" significa che chi usa questo modulo ('adc_reader') non ha bisogno di conoscere
 * i dettagli interni della struttura 'adc_reader_instance_s'. Lavora solo con il puntatore.
 * La definizione completa di 'struct adc_reader_instance_s' si troverà nel file .c.
 */
typedef struct adc_reader_instance_s* adc_reader_handle_t;

/**
 * Passed to the callback as voltage_mv when the ADC has failed ADC_READER_MAX_CONSECUTIVE_ERRORS
 * reads in a row, so the sensor module can drop its last value instead of keeping a stale one.
 */
#define ADC_READER_VOLTAGE_INVALID          (INT32_MIN)
#define ADC_READER_MAX_CONSECUTIVE_ERRORS   (3)

/**
 * @brief Definizione del tipo per una funzione di callback.
 * Questa funzione verrà chiamata dal modulo adc_reader per notificare un nuovo valore letto.
 *
 * @param reader_handle L'handle dell'istanza di adc_reader che ha prodotto il valore.
 * @param voltage_mv Il valore di tensione letto dal pin ADC, già convertito in millivolt (mV) e calibrato.
 * @param context Un puntatore void generico che può essere usato per passare dati aggiuntivi
 * (come un puntatore all'istanza del sensore specifico che ha registrato questa callback)
 * alla funzione di callback quando viene invocata.
 */
// Note: the first call happens from the reader task right after it starts, possibly before
// adc_reader_init() has returned and written *out_handle. Callbacks must not rely on their own
// copy of the handle being set yet.
typedef void (*adc_reader_value_callback_t)(adc_reader_handle_t reader_handle, int voltage_mv, void *context);

/**
 * @brief Struttura di configurazione per creare e inizializzare un'istanza del lettore ADC.
 * Un puntatore a questa struttura viene passato alla funzione 'adc_reader_init'.
 */
typedef struct {
    adc_unit_t unit;                // L'unità ADC da usare (es. ADC_UNIT_1). L'ESP32-H2 ne ha una.
    adc_channel_t channel;          // Il canale ADC specifico da leggere su quella unità (es. ADC_CHANNEL_0).
    adc_atten_t atten;              // L'attenuazione da applicare al segnale di input (es. ADC_ATTEN_DB_11 per range 0-3.3V).
    adc_bitwidth_t bitwidth;        // La risoluzione della lettura ADC (es. ADC_BITWIDTH_DEFAULT, solitamente 12 bit).
    uint32_t read_interval_ms;      // L'intervallo (in millisecondi) tra le letture ADC periodiche eseguite dal task interno.
    bool simulate_data;             // Flag: se 'true', il modulo genererà dati simulati invece di leggere l'ADC reale.

    // Parametri per la modalità di simulazione (usati solo se 'simulate_data' è true)
    int sim_adc_voltage_mv_min;     // Valore minimo (in mV) che la simulazione dovrebbe generare per il pin ADC.
    int sim_adc_voltage_mv_max;     // Valore massimo (in mV) che la simulazione dovrebbe generare per il pin ADC.

    adc_reader_value_callback_t callback; // Puntatore alla funzione di callback che l'utente (il modulo sensore) fornisce.
                                          // Verrà chiamata con ogni nuovo valore letto/simulato.
    void *callback_context;           // Un puntatore fornito dall'utente che verrà passato come argomento alla funzione di callback.
                                      // Utile per dare contesto alla callback.
    const char *log_tag_prefix;       // Un prefisso per il TAG usato nei log da questa istanza di adc_reader (es. "BATTERY", "PRESS").
                                      // Aiuta a distinguere i log se ci sono più istanze.
} adc_reader_config_t;

// --- PROTOTIPI DELLE FUNZIONI PUBBLICHE ---

/**
 * @brief Inizializza e avvia un'istanza del lettore ADC.
 * Crea le risorse necessarie (handle ADC, handle calibrazione, task per la lettura periodica).
 *
 * @param config Puntatore alla struttura 'adc_reader_config_t' contenente i parametri di configurazione.
 * La struttura e il suo contenuto devono rimanere validi solo per la durata di questa chiamata.
 * @param out_handle Puntatore a una variabile di tipo 'adc_reader_handle_t'. Se l'inizializzazione ha successo,
 * questa variabile verrà popolata con l'handle della nuova istanza creata.
 * @return 
 * - ESP_OK: se l'inizializzazione e l'avvio del task hanno avuto successo.
 * - ESP_ERR_INVALID_ARG: se uno degli argomenti non è valido (es. config o out_handle sono NULL, o callback è NULL).
 * - ESP_ERR_NO_MEM: se non è stato possibile allocare memoria per l'istanza o per il task.
 * - Altri codici di errore ESP-IDF se falliscono le API ADC o di calibrazione.
 */
esp_err_t adc_reader_init(const adc_reader_config_t *config, adc_reader_handle_t *out_handle);

/**
 * @brief De-inizializza e ferma un'istanza del lettore ADC.
 * Rilascia tutte le risorse allocate per questa istanza (task, handle ADC, handle calibrazione, memoria).
 *
 * @param handle L'handle dell'istanza adc_reader da de-inizializzare, precedentemente ottenuto da 'adc_reader_init'.
 * Se l'handle è NULL o l'istanza non è inizializzata, la funzione non fa nulla.
 */
void adc_reader_deinit(adc_reader_handle_t handle);

/**
 * @brief Controlla se l'istanza ADC specificata è attualmente in modalità simulazione.
 *
 * @param handle L'handle dell'istanza adc_reader.
 * @return 
 * - true: se l'istanza è in modalità simulazione.
 * - false: se l'istanza sta leggendo dall'ADC reale, o se l'handle non è valido/non inizializzato.
 */
bool adc_reader_is_simulating(adc_reader_handle_t handle);

#endif // ADC_READER_H (Fine della guardia di inclusione)