#include "fusion.h"

#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REPLAY_LINE_CAP    1024u
#define REPLAY_MAX_COLS    32u
#define REPLAY_RUNID_CAP   64u
#define REPLAY_FMT_CAP     24u
#define REPLAY_RULE5_IDX   7u
#define REPLAY_TEMP_MIN_C  (-40.0f)
#define REPLAY_TEMP_MAX_C  125.0f
#define REPLAY_HUM_MIN_PCT 0.0f
#define REPLAY_HUM_MAX_PCT 100.0f

typedef struct {
    int t_ms;
    int temp;
    int hum;
    int eco2;
    int tvoc;
    int mq2_mv;
    int flame_mv;
    int flags;
    int run_id;
    int group;
    int label;
    int event;
    int phase;
} col_map_t;

static void strip_eol(char *line)
{
    size_t n = strlen(line);
    while (n > 0u && (line[n - 1u] == '\n' || line[n - 1u] == '\r')) {
        line[--n] = '\0';
    }
}

static size_t split_csv_line(char *line, char *cols[], size_t max_cols)
{
    size_t count = 0u;
    char *p = line;

    while (count < max_cols) {
        char *dst;
        bool in_quotes = false;

        cols[count++] = p;
        dst = p;
        while (*p != '\0') {
            if (*p == '"') {
                if (in_quotes && p[1] == '"') {
                    *dst++ = '"';
                    p += 2;
                } else {
                    in_quotes = !in_quotes;
                    p++;
                }
            } else if (*p == ',' && !in_quotes) {
                p++;
                break;
            } else {
                *dst++ = *p++;
            }
        }
        *dst = '\0';
        if (*p == '\0' && (p == cols[count - 1u] || p[-1] != ',')) {
            break;
        }
    }
    return count;
}

static void init_col_map(col_map_t *m)
{
    m->t_ms = -1;
    m->temp = -1;
    m->hum = -1;
    m->eco2 = -1;
    m->tvoc = -1;
    m->mq2_mv = -1;
    m->flame_mv = -1;
    m->flags = -1;
    m->run_id = -1;
    m->group = -1;
    m->label = -1;
    m->event = -1;
    m->phase = -1;
}

static bool resolve_columns(char *const cols[], size_t ncols, col_map_t *m)
{
    size_t i;

    init_col_map(m);
    for (i = 0u; i < ncols; i++) {
        const char *h = cols[i];
        if (strcmp(h, "t_ms") == 0) {
            m->t_ms = (int)i;
        } else if (strcmp(h, "temp") == 0) {
            m->temp = (int)i;
        } else if (strcmp(h, "hum") == 0) {
            m->hum = (int)i;
        } else if (strcmp(h, "eco2") == 0) {
            m->eco2 = (int)i;
        } else if (strcmp(h, "tvoc") == 0) {
            m->tvoc = (int)i;
        } else if (strcmp(h, "mq2_mv") == 0) {
            m->mq2_mv = (int)i;
        } else if (strcmp(h, "flame_mv") == 0) {
            m->flame_mv = (int)i;
        } else if (strcmp(h, "flags") == 0) {
            m->flags = (int)i;
        } else if (strcmp(h, "run_id") == 0) {
            m->run_id = (int)i;
        } else if (strcmp(h, "group") == 0) {
            m->group = (int)i;
        } else if (strcmp(h, "label") == 0) {
            m->label = (int)i;
        } else if (strcmp(h, "event") == 0) {
            m->event = (int)i;
        } else if (strcmp(h, "phase") == 0) {
            m->phase = (int)i;
        }
    }

    return m->t_ms >= 0 && m->temp >= 0 && m->hum >= 0 &&
           m->eco2 >= 0 && m->tvoc >= 0 && m->mq2_mv >= 0 &&
           m->flame_mv >= 0 && m->flags >= 0;
}

static const char *col_str(char *const cols[], size_t ncols, int idx)
{
    if (idx < 0 || (size_t)idx >= ncols) {
        return "";
    }
    return cols[idx];
}

static float parse_opt_float(const char *s)
{
    char *end = NULL;
    float v;

    if (s == NULL) {
        return (float)NAN;
    }
    while (*s != '\0' && isspace((unsigned char)*s)) {
        s++;
    }
    if (*s == '\0') {
        return (float)NAN;
    }
    v = strtof(s, &end);
    if (end == s || !isfinite(v)) {
        return (float)NAN;
    }
    return v;
}

static float filter_phys_range(float v, float lo, float hi)
{
    if (!isfinite(v) || v < lo || v > hi) {
        return (float)NAN;
    }
    return v;
}

static void fmt_opt_float(char *dst, size_t cap, float v, const char *fmt)
{
    if (!isfinite(v)) {
        dst[0] = '\0';
        return;
    }
    (void)snprintf(dst, cap, fmt, (double)v);
}

static bool ci_contains(const char *hay, const char *needle)
{
    size_t nlen = strlen(needle);
    size_t i;

    if (hay == NULL || nlen == 0u) {
        return false;
    }
    for (; *hay != '\0'; hay++) {
        for (i = 0u; i < nlen; i++) {
            if (tolower((unsigned char)hay[i]) !=
                tolower((unsigned char)needle[i])) {
                break;
            }
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

static const char *infer_label(const char *label_col, const char *group_col)
{
    if (label_col != NULL && label_col[0] != '\0') {
        return label_col;
    }
    if (ci_contains(group_col, "smolder") ||
        ci_contains(group_col, "flaming") ||
        ci_contains(group_col, "fire")) {
        return "f";
    }
    if (ci_contains(group_col, "nuisance")) {
        return "u";
    }
    return "n";
}

static const char *state_name(fstate_t s)
{
    switch (s) {
    case ST_CAUTION:
        return "ST_CAUTION";
    case ST_WARNING:
        return "ST_WARNING";
    case ST_FIRE:
        return "ST_FIRE";
    default:
        return "ST_NORMAL";
    }
}

static void print_usage(const char *prog)
{
    fprintf(stderr,
            "Usage: %s <input.csv> [output.csv] [--base-init-ms <ms>]\n"
            "          [--ols-min-span-ms <ms>] [--ols-min-samples <n>]\n"
            "          [--rule5-nl] [--flame-inverted] [--engine fuzzy|tree|hybrid]\n",
            prog);
}

int main(int argc, char **argv)
{
    fusion_params_t params = FUSION_PARAMS_DEFAULT;
    const infer_engine_t *eng = &INFER_FUZZY;
    const char *in_path = NULL;
    const char *out_path = NULL;
    FILE *fin = NULL;
    FILE *fout = NULL;
    char line[REPLAY_LINE_CAP];
    char *cols[REPLAY_MAX_COLS];
    col_map_t cmap;
    fusion_t fus;
    bool initialized = false;
    char prev_run[REPLAY_RUNID_CAP] = "";
    int i;

    for (i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "--base-init-ms") == 0 && (i + 1) < argc) {
            params.base_init_ms = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(arg, "--ols-min-span-ms") == 0 && (i + 1) < argc) {
            params.ols_min_span_ms = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(arg, "--ols-min-samples") == 0 && (i + 1) < argc) {
            params.ols_min_samples = (uint8_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(arg, "--rule5-nl") == 0) {
            params.rules[REPLAY_RULE5_IDX].terms[FUZZ_S] = TERM_NL;
        } else if (strcmp(arg, "--flame-inverted") == 0) {
            params.flame_ao_inverted = true;
        } else if (strcmp(arg, "--engine") == 0 && (i + 1) < argc) {
            const char *ename = argv[++i];
            if (strcmp(ename, "fuzzy") == 0) {
                eng = &INFER_FUZZY;
            } else if (strcmp(ename, "tree") == 0) {
                eng = &INFER_TREE;
            } else if (strcmp(ename, "hybrid") == 0) {
                eng = &INFER_HYBRID;
            } else {
                fprintf(stderr, "fusion_replay: unknown engine '%s'\n", ename);
                return 2;
            }
        } else if (arg[0] == '-' && arg[1] != '\0') {
            print_usage(argv[0]);
            return 2;
        } else if (in_path == NULL) {
            in_path = arg;
        } else if (out_path == NULL) {
            out_path = arg;
        } else {
            print_usage(argv[0]);
            return 2;
        }
    }

    if (in_path == NULL) {
        print_usage(argv[0]);
        return 2;
    }

    fin = fopen(in_path, "r");
    if (fin == NULL) {
        fprintf(stderr, "fusion_replay: failed to open input '%s'\n", in_path);
        return 2;
    }

    if (out_path != NULL && strcmp(out_path, "-") != 0) {
        fout = fopen(out_path, "w");
        if (fout == NULL) {
            fprintf(stderr, "fusion_replay: failed to open output '%s'\n", out_path);
            fclose(fin);
            return 2;
        }
    } else {
        fout = stdout;
    }

    if (fgets(line, (int)sizeof(line), fin) == NULL) {
        fprintf(stderr, "fusion_replay: empty CSV '%s'\n", in_path);
        fclose(fin);
        if (fout != stdout) {
            fclose(fout);
        }
        return 2;
    }

    {
        char *hdr = line;
        size_t ncols;
        /* Strip UTF-8 BOM if present. */
        if ((unsigned char)hdr[0] == 0xEFu &&
            (unsigned char)hdr[1] == 0xBBu &&
            (unsigned char)hdr[2] == 0xBFu) {
            hdr += 3;
        }
        strip_eol(hdr);
        ncols = split_csv_line(hdr, cols, REPLAY_MAX_COLS);
        if (!resolve_columns(cols, ncols, &cmap)) {
            fprintf(stderr,
                    "fusion_replay: missing required CSV columns in '%s'\n",
                    in_path);
            fclose(fin);
            if (fout != stdout) {
                fclose(fout);
            }
            return 2;
        }
    }

    fprintf(fout,
            "run_id,t_ms,label,event,phase,temp,hum,eco2,tvoc,mq2_mv,flame_mv,"
            "flags,n_T,n_R,n_S,n_G,n_F,n_H,pred_risk,pred_state,warmup,"
            "insufficient,fired\n");

    while (fgets(line, (int)sizeof(line), fin) != NULL) {
        size_t ncols;
        const char *run_id;
        const char *label;
        const char *event;
        const char *phase;
        fusion_in_t in;
        fusion_out_t out;
        float fuzz_v[FUZZ_COUNT];
        uint8_t fuzz_valid = 0u;

        strip_eol(line);
        if (line[0] == '\0') {
            continue;
        }
        ncols = split_csv_line(line, cols, REPLAY_MAX_COLS);
        if (ncols < 8u) {
            continue;
        }

        run_id = col_str(cols, ncols, cmap.run_id);
        if (run_id[0] == '\0') {
            run_id = "run0";
        }
        if (!initialized || strcmp(run_id, prev_run) != 0) {
            fusion_init(&fus, &params, eng);
            snprintf(prev_run, sizeof(prev_run), "%s", run_id);
            initialized = true;
        }

        in.t_ms = (uint32_t)strtoul(col_str(cols, ncols, cmap.t_ms), NULL, 10);
        in.temp = filter_phys_range(
            parse_opt_float(col_str(cols, ncols, cmap.temp)),
            REPLAY_TEMP_MIN_C, REPLAY_TEMP_MAX_C);
        in.hum = filter_phys_range(
            parse_opt_float(col_str(cols, ncols, cmap.hum)),
            REPLAY_HUM_MIN_PCT, REPLAY_HUM_MAX_PCT);
        in.eco2 = parse_opt_float(col_str(cols, ncols, cmap.eco2));
        in.tvoc = parse_opt_float(col_str(cols, ncols, cmap.tvoc));
        in.mq2_mv = parse_opt_float(col_str(cols, ncols, cmap.mq2_mv));
        in.flame_mv = parse_opt_float(col_str(cols, ncols, cmap.flame_mv));
        in.flags = (uint16_t)strtoul(col_str(cols, ncols, cmap.flags), NULL, 0);

        fusion_tick(&fus, in.t_ms);
        fusion_update(&fus, &in, &out);
        fuzzy_build_inputs(&out.feat, fuzz_v, &fuzz_valid);

        label = infer_label(col_str(cols, ncols, cmap.label),
                            col_str(cols, ncols, cmap.group));
        event = col_str(cols, ncols, cmap.event);
        phase = col_str(cols, ncols, cmap.phase);

        {
            char s_t[REPLAY_FMT_CAP], s_h[REPLAY_FMT_CAP];
            char s_e[REPLAY_FMT_CAP], s_v[REPLAY_FMT_CAP];
            char s_m[REPLAY_FMT_CAP], s_f[REPLAY_FMT_CAP];

            fmt_opt_float(s_t, sizeof(s_t), in.temp, "%.3f");
            fmt_opt_float(s_h, sizeof(s_h), in.hum, "%.3f");
            fmt_opt_float(s_e, sizeof(s_e), in.eco2, "%.1f");
            fmt_opt_float(s_v, sizeof(s_v), in.tvoc, "%.1f");
            fmt_opt_float(s_m, sizeof(s_m), in.mq2_mv, "%.1f");
            fmt_opt_float(s_f, sizeof(s_f), in.flame_mv, "%.1f");
            fprintf(fout,
                    "%s,%lu,%s,%s,%s,%s,%s,%s,%s,%s,%s,%u,"
                    "%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.2f,%s,%d,%d,0x%08x\n",
                    run_id, (unsigned long)in.t_ms, label, event, phase,
                    s_t, s_h, s_e, s_v, s_m, s_f,
                    (unsigned)in.flags,
                    (double)fuzz_v[FUZZ_T], (double)fuzz_v[FUZZ_R],
                    (double)fuzz_v[FUZZ_S], (double)fuzz_v[FUZZ_G],
                    (double)fuzz_v[FUZZ_F], (double)fuzz_v[FUZZ_H],
                    (double)out.risk, state_name(out.state),
                    out.warmup ? 1 : 0, out.insufficient ? 1 : 0,
                    (unsigned)out.fired);
        }
    }

    fclose(fin);
    if (fout != stdout) {
        fclose(fout);
    }
    return 0;
}
