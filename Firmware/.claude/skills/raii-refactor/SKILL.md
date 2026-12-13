---
name: raii-refactor
description: Converte un modulo del firmware WaterDispenser alla gestione risorse "RAII in C" (cleanup unico con ESP_GOTO_ON_ERROR, deinit idempotente, lock con ambito via __attribute__((cleanup)), stop cooperativo dei task). Usare quando si scrive o si modifica un init/deinit, un mutex, un task, un handle ADC/GPIO/ISR o il lock Zigbee.
---

# Refactoring RAII (in C) di un modulo

Regole complete: [`Firmware/.claude/rules/raii-risorse.md`](../../rules/raii-risorse.md). Comandi `idf.py` sempre da `Firmware/`.

## 1. Inventario delle risorse

Per il modulo scelto, elencare in una tabella ogni risorsa con: dove viene acquisita, dove rilasciata, proprietario, percorsi di errore che la perdono. Tipi da cercare:
`calloc/malloc`, `xSemaphoreCreate*`, `xTaskCreate*`, `xQueueCreate`, `adc_oneshot_new_unit`, `adc_cali_create_*`, `gpio_config`, `gpio_install_isr_service`, `gpio_isr_handler_add`, `esp_zb_lock_acquire`, nSLEEP dei DRV8833.

## 2. Helper

Se `Firmware/main/include/raii.h` non esiste, copiarlo da [`templates/raii.h`](templates/raii.h). È header-only: non va aggiunto a `SRCS`.

## 3. Init con un solo cleanup

```c
#include "esp_check.h"

esp_err_t xxx_init_and_start(...)
{
    esp_err_t ret = ESP_OK;
    if (s_is_initialized) return ESP_OK;

    s_data_mutex = xSemaphoreCreateMutex();
    ESP_GOTO_ON_FALSE(s_data_mutex, ESP_ERR_NO_MEM, err, TAG, "mutex");

    ESP_GOTO_ON_ERROR(gpio_config(&io_conf), err, TAG, "gpio_config");
    s_gpio_configured = true;

    ESP_GOTO_ON_FALSE(xTaskCreate(task, "xxx", STACK, NULL, PRIO, &s_task) == pdPASS,
                      ESP_ERR_NO_MEM, err, TAG, "task");

    s_is_initialized = true;           // sempre per ultimo
    return ESP_OK;

err:
    xxx_release_all();                 // stessa funzione usata da deinit
    return ret;
}
```

`xxx_release_all()` rilascia in ordine inverso, controlla ogni handle prima di rilasciarlo e lo azzera; `xxx_deinit()` la chiama. Così init parziale e deinit condividono un solo codice.

## 4. Lock con ambito

```c
float xxx_get_value(void)
{
    SCOPED_MUTEX(g, s_data_mutex, pdMS_TO_TICKS(100));
    if (!g.locked) return 0.0f;
    return s_value;                    // give automatico dopo la copia del valore
}
```

Per lo stack Zigbee da task esterni:

```c
{
    SCOPED_ZB_LOCK(zb, portMAX_DELAY);
    esp_zb_zcl_set_attribute_val(...);
}
```

Copiare i dati in locale e loggare **fuori** dal lock.

## 5. Task con stop cooperativo

Sostituire `vTaskDelete(handle)` esterno con: flag/notify di stop → il task esce dal loop, segnala un semaforo binario "fermato" e chiama `vTaskDelete(NULL)` → `deinit` attende il semaforo con timeout e solo dopo libera mutex e handle. Usare `ulTaskNotifyTake(pdTRUE, periodo)` al posto di `vTaskDelay` così lo stop è immediato.

## 6. Verifica

1. `idf.py build` senza warning nuovi (skill `build-flash`).
2. Agente `resource-auditor` sul modulo modificato.
3. Se il modulo tocca Zigbee o consumi: agenti `zigbee-expert` / `low-power-expert`.
4. Con hardware: provare anche il percorso di errore (es. canale ADC non valido) e controllare nei log che nulla resti allocato (`heap_caps_get_free_size` prima/dopo init+deinit).

## Non fare

- Non introdurre C++ senza approvazione esplicita dell'utente.
- Non cambiare comportamento funzionale (scale ZCL, pin, tempi valvole) nello stesso commit del refactoring.
