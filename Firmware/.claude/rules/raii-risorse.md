# Regole di gestione risorse (RAII in C) — WaterDispenser

Il firmware è in **C** (ESP-IDF, GCC/RISC-V). Il C non ha distruttori, quindi "RAII" qui significa: **ogni risorsa ha un solo proprietario, viene acquisita in un punto e rilasciata in modo garantito e in ordine inverso, su ogni percorso di uscita**. Si ottiene con i pattern sotto. Una migrazione a C++ (wrapper con distruttori) è una scelta separata da approvare esplicitamente: finché non c'è, NON introdurre file `.cpp`.

Percorsi relativi a `Firmware/`. Helper di riferimento: [`Firmware/.claude/skills/raii-refactor/templates/raii.h`](../skills/raii-refactor/templates/raii.h) (da copiare in `main/include/raii.h` quando un modulo viene convertito).

## 1. Proprietà

- Ogni risorsa (handle ADC/calibrazione, mutex/semaforo, task, coda, timer, memoria `malloc/calloc`, GPIO configurato, handler ISR, servizio ISR, lock Zigbee, nSLEEP dei DRV8833) ha **un solo modulo proprietario**, che la crea e la distrugge. Documentarlo nel commento della struttura/variabile (`// proprietario: adc_reader`).
- Risorse hardware condivise (unità ADC1, servizio ISR GPIO, nSLEEP comune) vanno gestite da **un unico modulo con conteggio dei riferimenti** (`acquire`/`release`), non create da ogni utilizzatore.
- Dopo il rilascio, il puntatore/handle va azzerato (`NULL`, `GPIO_NUM_NC`): i `deinit` devono essere **idempotenti** e sicuri anche su init parziale.

## 2. Inizializzazione: un solo percorso di cleanup

- Nelle funzioni `*_init*()` con più acquisizioni usare **`ESP_GOTO_ON_ERROR` / `ESP_GOTO_ON_FALSE` (da `esp_check.h`) e una sola etichetta `err:`** che rilascia in ordine inverso. Vietato duplicare il codice di rollback in ogni `if` di errore.
- In alternativa, `init` può chiamare il proprio `deinit()` sul percorso di errore, a patto che `deinit` sia idempotente e gestisca lo stato parziale.
- Lo stato "inizializzato" (`s_is_initialized = true`) si imposta **per ultimo**, e solo dopo che tutte le risorse sono valide.
- Mai `ESP_ERROR_CHECK` dentro moduli riutilizzabili: restituire `esp_err_t`. `ESP_ERROR_CHECK` è ammesso solo in `app_main` per init critiche.
- Ogni valore di ritorno di creazione (`xTaskCreate`, `xSemaphoreCreateMutex`, `calloc`, `adc_*_new_*`, `gpio_*`, `esp_zb_*` che restituisce `esp_err_t`) va controllato.

## 3. Lock con ambito (scope guard)

- Sezioni critiche brevi: usare `SCOPED_MUTEX(m, timeout)` / `SCOPED_ZB_LOCK()` di `raii.h` (basati su `__attribute__((cleanup))`), così il rilascio avviene a ogni `return`/`break`.
- Se non si usa la macro, la coppia take/give deve stare **nella stessa funzione, senza `return` in mezzo**.
- Mai chiamare log lunghi, callback esterne, `vTaskDelay` o funzioni bloccanti con un mutex preso. Copiare i dati in locale, rilasciare, poi loggare.
- Le letture di dati protetti (anche nei log) vanno fatte sotto mutex o su copie locali.
- Le chiamate allo stack Zigbee da task diversi da `esp_zb_task` vanno racchiuse in `esp_zb_lock_acquire(portMAX_DELAY)` / `esp_zb_lock_release()` (o `SCOPED_ZB_LOCK()`).

## 4. Task FreeRTOS

- Un task non va mai cancellato dall'esterno con `vTaskDelete(handle)` mentre può tenere un mutex o essere dentro una callback. Fermarlo con un **flag di stop / notifica** e attendere la sua uscita (es. `xTaskNotifyGive` + semaforo "fermato"), poi il task fa `vTaskDelete(NULL)`.
- Il task non deve usare risorse (mutex, handle) che il `deinit` distrugge prima che il task sia terminato. Ordine di `deinit`: fermare task/ISR → liberare handle hardware → eliminare mutex → `free`.
- Le dimensioni di stack vanno giustificate (misurare con `uxTaskGetStackHighWaterMark`), non 8192 "per sicurezza".

## 5. Risorse hardware con stato pericoloso

- Le valvole sono la risorsa più critica: abilitare i DRV8833 (nSLEEP alto) e applicare un impulso è un'acquisizione che deve **sempre** terminare con `disable_drivers()` (COAST + nSLEEP basso), anche in caso di errore. Usare `SCOPED_DRV8833_AWAKE()` o un'unica uscita.
- `bistable_valve_pulse` va serializzata con un mutex: nSLEEP è condiviso e un `disable` concorrente interromperebbe l'impulso di un'altra valvola.
- Non ridurre `VALVE_PULSE_DURATION_MS` sotto 30 ms; ritardi < 1 tick (`CONFIG_FREERTOS_HZ=100` → 10 ms) vanno fatti con `esp_rom_delay_us`, non con `pdMS_TO_TICKS`.

## 6. Memoria e oggetti Zigbee

- Niente allocazione dinamica nel ciclo di lettura/report; allocare in init, liberare in deinit.
- I buffer passati a `esp_zb_*_add_attr` devono restare validi quanto richiesto dallo stack: verificare se lo stack copia il valore; nel dubbio usare `static`.
- Le stringhe ZCL hanno il primo byte = lunghezza; controllare che la lunghezza non superi il buffer.

## Verifica

Dopo una modifica che tocca risorse, invocare l'agente `resource-auditor` (sola lettura) e, se tocca lo stack Zigbee o il consumo, anche `zigbee-expert` / `low-power-expert`.
