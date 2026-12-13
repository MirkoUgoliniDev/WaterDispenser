/**
 * @file raii.h
 * @brief Helper "RAII in C" per ESP-IDF (GCC): lock con ambito e rilascio automatico.
 *
 * Basato su __attribute__((cleanup)): la funzione di cleanup viene chiamata quando
 * la variabile esce dallo scope (return, break, fine blocco). NON viene chiamata
 * con longjmp né se il task viene cancellato con vTaskDelete dall'esterno.
 *
 * Template della skill raii-refactor: copiarlo in main/include/raii.h quando
 * si converte il primo modulo.
 */
#pragma once

#include <stdbool.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_zigbee_core.h"

#define RAII_CONCAT_(a, b) a##b
#define RAII_CONCAT(a, b)  RAII_CONCAT_(a, b)
#define RAII_UNIQUE(name)  RAII_CONCAT(name, __LINE__)

/* ---------------------------------------------------------------- mutex --- */

typedef struct {
    SemaphoreHandle_t mutex;
    bool locked;
} raii_mutex_guard_t;

static inline void raii_mutex_guard_release(raii_mutex_guard_t *g)
{
    if (g->locked && g->mutex) {
        xSemaphoreGive(g->mutex);
        g->locked = false;
    }
}

static inline raii_mutex_guard_t raii_mutex_guard_take(SemaphoreHandle_t m, TickType_t timeout)
{
    raii_mutex_guard_t g = { .mutex = m, .locked = false };
    if (m) {
        g.locked = (xSemaphoreTake(m, timeout) == pdTRUE);
    }
    return g;
}

/**
 * Prende il mutex fino alla fine dello scope. Uso:
 *
 *   SCOPED_MUTEX(guard, s_data_mutex, pdMS_TO_TICKS(100));
 *   if (!guard.locked) { return ESP_ERR_TIMEOUT; }
 *   ... sezione critica ...
 *   // rilascio automatico
 */
#define SCOPED_MUTEX(guard, m, timeout) \
    raii_mutex_guard_t guard __attribute__((cleanup(raii_mutex_guard_release))) = \
        raii_mutex_guard_take((m), (timeout))

/* ---------------------------------------------------------- lock Zigbee --- */

typedef struct { bool locked; } raii_zb_guard_t;

static inline void raii_zb_guard_release(raii_zb_guard_t *g)
{
    if (g->locked) {
        esp_zb_lock_release();
        g->locked = false;
    }
}

static inline raii_zb_guard_t raii_zb_guard_take(TickType_t timeout)
{
    raii_zb_guard_t g = { .locked = esp_zb_lock_acquire(timeout) };
    return g;
}

/** Prende il lock dello stack Zigbee fino alla fine dello scope (task diversi da esp_zb_task). */
#define SCOPED_ZB_LOCK(guard, timeout) \
    raii_zb_guard_t guard __attribute__((cleanup(raii_zb_guard_release))) = \
        raii_zb_guard_take(timeout)

/* --------------------------------------------------------------- memoria --- */

static inline void raii_free_ptr(void *pp)
{
    void **p = (void **)pp;
    free(*p);
    *p = NULL;
}

/**
 * Puntatore liberato a fine scope. Per trasferire la proprietà usare RAII_TAKE:
 *   AUTO_FREE uint8_t *buf = malloc(n);
 *   ...
 *   *out = RAII_TAKE(buf);   // buf diventa NULL, nessun free
 */
#define AUTO_FREE __attribute__((cleanup(raii_free_ptr)))

#define RAII_TAKE(p) ({ __typeof__(p) raii_tmp_ = (p); (p) = NULL; raii_tmp_; })
