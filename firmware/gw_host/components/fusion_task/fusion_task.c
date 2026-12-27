#include "fusion_task.h"

#include <math.h>
#include <stdbool.h>
#include <stdio.h>

#include "alarm_out.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "fusion.h"
#include "net_mqtt.h"
#include "proto_ndjson.h"
#include "shared_config.h"
#include "uart_link.h"

#define FUSION_US_PER_MS     1000LL
#define FUSION_TICK_MS       1000u
#define FUSION_FMT_BUF       20
#define FUSION_CSV_BUF       320
#define FUSION_BOOT_PINGS    2
#define FUSION_STALE_SEQ_WIN 16u
#define FUSION_REBOOT_GAP_MS 10000u
#define FUSION_INIT_FLAGS    ((uint16_t)(NODE_FLAG_GAS_BAD | NODE_FLAG_MQ2_WARM))

static const char *TAG = "FUS";

static fusion_t s_fusion;
static uint32_t s_poll_ms = FUSION_TICK_MS;
static bool s_started;

static float opt_val(const rpt_t *r, uint32_t flag, float v)
{
    return ((r->valid & flag) != 0u && isfinite(v)) ? v : NAN;
}

static float finite_or_zero(float v)
{
    return isfinite(v) ? v : 0.0f;
}

static const char *state_name(fstate_t st)
{
    static const char *const k_names[] = { "NORMAL", "CAUTION", "WARNING", "FIRE" };
    return ((unsigned)st <= (unsigned)ST_FIRE) ? k_names[st] : "NORMAL";
}

static alarm_state_t map_alarm_state(fstate_t st, bool warmup, bool node_online)
{
    if (st == ST_FIRE) return ALARM_FIRE;
    if (!node_online) return ALARM_NODE_OFFLINE;
    if (warmup && st == ST_NORMAL) return ALARM_WARMUP;
    if (st == ST_WARNING) return ALARM_WARNING;
    if (st == ST_CAUTION) return ALARM_CAUTION;
    return ALARM_NORMAL;
}

static void fmt_opt(char *dst, size_t cap, bool ok, float v, const char *fmt)
{
    if (!ok || !isfinite(v)) {
        dst[0] = '\0';
        return;
    }
    snprintf(dst, cap, fmt, (double)v);
}

static void print_fusion_csv(const rpt_t *r, uint32_t t_ms, uint16_t flags, const fusion_out_t *out)
{
    char t[FUSION_FMT_BUF], h[FUSION_FMT_BUF], c[FUSION_FMT_BUF];
    char v[FUSION_FMT_BUF], m[FUSION_FMT_BUF], f[FUSION_FMT_BUF];
    fmt_opt(t, sizeof(t), (r->valid & RPT_HAS_TEMP) != 0u, r->temp, "%.2f");
    fmt_opt(h, sizeof(h), (r->valid & RPT_HAS_HUM) != 0u, r->hum, "%.2f");
    fmt_opt(c, sizeof(c), (r->valid & RPT_HAS_ECO2) != 0u, r->eco2, "%.0f");
    fmt_opt(v, sizeof(v), (r->valid & RPT_HAS_TVOC) != 0u, r->tvoc, "%.0f");
    fmt_opt(m, sizeof(m), (r->valid & RPT_HAS_MQ2) != 0u, r->mq2_mv, "%.1f");
    fmt_opt(f, sizeof(f), (r->valid & RPT_HAS_FLAME) != 0u, r->flame_mv, "%.1f");

    float n_g = fmaxf(out->feat.n[F_ECO2_D], out->feat.n[F_TVOC_D]);
    const char *node = (r->ieee[0] != '\0') ? r->ieee : "unknown";
    char line[FUSION_CSV_BUF];
    int n = snprintf(line, sizeof(line),
                     "CSV,%lu,%s,%lu,%s,%s,%s,%s,%s,%s,%u,%d,%u,"
                     "%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.1f,%d\n",
                     (unsigned long)t_ms, node, (unsigned long)r->seq,
                     t, h, c, v, m, f, (unsigned)flags, (int)r->rssi, (unsigned)r->lqi,
                     (double)out->feat.n[F_T_D], (double)out->feat.n[F_T_RATE],
                     (double)out->feat.n[F_SMOKE], (double)n_g,
                     (double)out->feat.n[F_FLAME], (double)out->feat.n[F_HUM_D],
                     (double)out->risk, (int)out->state);
    if (n > 0 && n < (int)sizeof(line)) {
        fputs(line, stdout);
        fflush(stdout);
    }
}

static void fusion_worker(void *arg)
{
    QueueHandle_t q = (QueueHandle_t)arg;
    rpt_t rpt;
    fusion_out_t out;
    fstate_t prev_st = ST_NORMAL;
    bool last_warmup = true;
    uint16_t last_flags = FUSION_INIT_FLAGS;
    uint32_t last_seq = 0u;
    uint32_t last_rpt_ms = 0u;
    int ping_left = FUSION_BOOT_PINGS;
    uint32_t last_tick_ms = (uint32_t)(esp_timer_get_time() / FUSION_US_PER_MS);

    for (;;) {
        BaseType_t got = xQueueReceive(q, &rpt, pdMS_TO_TICKS(s_poll_ms));
        uint32_t now_ms = (uint32_t)(esp_timer_get_time() / FUSION_US_PER_MS);

        if ((uint32_t)(now_ms - last_tick_ms) >= FUSION_TICK_MS) {
            fusion_tick(&s_fusion, now_ms);
            last_tick_ms = now_ms;
        }

        if (got == pdTRUE) {
            if (rpt.seq != 0u) {
                bool is_stale = (last_seq != 0u) && (rpt.seq <= last_seq) &&
                                ((last_seq - rpt.seq) <= FUSION_STALE_SEQ_WIN) &&
                                ((uint32_t)(now_ms - last_rpt_ms) < FUSION_REBOOT_GAP_MS);
                if (!is_stale) {
                    if (last_seq != 0u && rpt.seq < last_seq) {
                        last_flags = FUSION_INIT_FLAGS;
                    }
                    last_seq = rpt.seq;
                    last_rpt_ms = now_ms;
                    if ((rpt.valid & RPT_HAS_FLAGS) != 0u) {
                        last_flags = rpt.flags;
                    }
                    const fusion_in_t in = {
                        .t_ms = now_ms,
                        .temp = opt_val(&rpt, RPT_HAS_TEMP, rpt.temp),
                        .hum = opt_val(&rpt, RPT_HAS_HUM, rpt.hum),
                        .eco2 = opt_val(&rpt, RPT_HAS_ECO2, rpt.eco2),
                        .tvoc = opt_val(&rpt, RPT_HAS_TVOC, rpt.tvoc),
                        .mq2_mv = opt_val(&rpt, RPT_HAS_MQ2, rpt.mq2_mv),
                        .flame_mv = opt_val(&rpt, RPT_HAS_FLAME, rpt.flame_mv),
                        .flags = last_flags,
                    };
                    fusion_update(&s_fusion, &in, &out);
                    print_fusion_csv(&rpt, now_ms, last_flags, &out);

                    const char *st_str = state_name(out.state);
                    (void)net_mqtt_publish_telemetry(&rpt, out.risk, st_str);

                    if ((out.state == ST_WARNING || out.state == ST_FIRE) && out.state != prev_st) {
                        const char *node = (rpt.ieee[0] != '\0') ? rpt.ieee : "unknown";
                        (void)net_mqtt_publish_alarm(
                            node, st_str, out.risk,
                            finite_or_zero(in.temp), finite_or_zero(in.mq2_mv),
                            finite_or_zero(in.hum), finite_or_zero(in.eco2),
                            finite_or_zero(in.tvoc), finite_or_zero(in.flame_mv));
                        ESP_LOGW(TAG, "BU|FUSION|ALARM|state=%s|risk=%.1f|fired=0x%08lx",
                                 st_str, (double)out.risk, (unsigned long)out.fired);
                    }
                    prev_st = out.state;
                    last_warmup = out.warmup;
                }
            }
        } else if (ping_left > 0) {
            ping_left--;
            esp_err_t err = uart_link_send_cmd(OP_PING, 0);
            ESP_LOGI(TAG, "BU|HOST|PING|%s", esp_err_to_name(err));
        }

        alarm_out_set_state(map_alarm_state(fusion_state(&s_fusion),
                                            last_warmup, uart_link_any_node_online()));
    }
}

esp_err_t fusion_task_start(uint32_t stack_size, UBaseType_t prio, uint32_t poll_ms)
{
    if (s_started) return ESP_ERR_INVALID_STATE;
    QueueHandle_t q = uart_link_rpt_queue();
    if (q == NULL) return ESP_ERR_INVALID_STATE;

    if (poll_ms > 0u) s_poll_ms = poll_ms;
    fusion_init(&s_fusion, NULL, &INFER_HYBRID);

    if (xTaskCreate(fusion_worker, "fusion_task", stack_size, q, prio, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    s_started = true;
    ESP_LOGI(TAG, "BU|FUSION|START|engine=%s", INFER_HYBRID.name);
    return ESP_OK;
}
