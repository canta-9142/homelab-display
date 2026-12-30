#include "prometheus.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core_json.h"

typedef struct {
    const char *data;
    size_t size;
    JSONTypes_t type;
} Value;

static Value lookup(Value root, const char *path)
{
    Value value;
    if (JSON_SearchConst(root.data, root.size, path, strlen(path),
                         &value.data, &value.size, &value.type) != JSONSuccess) {
        return (Value){0};
    }
    return value;
}

static bool equals(Value value, const char *text)
{
    return value.data && value.type == JSONString && value.size == strlen(text) &&
           memcmp(value.data, text, value.size) == 0;
}

static bool number(Value value, JSONTypes_t type, double *out)
{
    char text[48];
    if (!value.data || value.type != type || !value.size || value.size >= sizeof(text)) {
        return false;
    }
    memcpy(text, value.data, value.size);
    text[value.size] = '\0';
    if (strspn(text, "0123456789.eE+-") != value.size) {
        return false;
    }
    char *end;
    *out = strtod(text, &end);
    return end == text + value.size && isfinite(*out);
}

static Value vector(const char *body, size_t size)
{
    Value root = {body, size, JSONObject};
    if (JSON_Validate(body, size) != JSONSuccess ||
        !equals(lookup(root, "status"), "success") ||
        !equals(lookup(root, "data.resultType"), "vector")) {
        return (Value){0};
    }
    return lookup(root, "data.result");
}

typedef struct {
    double evaluated;
    double value;
    double observed;
    unsigned seen;
    bool invalid;
} Pair;

FetchStatus prom_parse(const char *body, size_t size, Readings *out)
{
    if (!size) {
        return FETCH_EMPTY;
    }
    if (size > PROM_BODY_LIMIT) {
        return FETCH_TOO_LARGE;
    }
    Value rows = vector(body, size);
    if (rows.type != JSONArray) return FETCH_INVALID;
    Pair pairs[NODE_COUNT][METRIC_COUNT] = {0};
    for (unsigned i = 0; ; ++i) {
        char path[12];
        snprintf(path, sizeof(path), "[%u]", i);
        Value row = lookup(rows, path);
        if (!row.data) {
            break;
        }
        if (i >= NODE_COUNT * METRIC_COUNT * 2) {
            return FETCH_INVALID;
        }
        Value instance = lookup(row, "metric.instance");
        unsigned n = 0;
        while (n < NODE_COUNT && !equals(instance, nodes[n].id)) {
            ++n;
        }
        Value field = lookup(row, "metric.field");
        bool memory = equals(field, "memory") || equals(field, "memory_observed");
        if (n == NODE_COUNT || (!memory && !equals(field, "cpu") && !equals(field, "observed"))) {
            return FETCH_INVALID;
        }
        bool observed = equals(field, memory ? "memory_observed" : "observed");
        Pair *pair = &pairs[n][memory ? METRIC_MEMORY : METRIC_CPU];
        unsigned bit = observed ? 2 : 1;
        Value tuple = lookup(row, "value");
        double evaluated, value;
        if ((pair->seen & bit) || tuple.type != JSONArray || lookup(tuple, "[2]").data ||
            !number(lookup(tuple, "[0]"), JSONNumber, &evaluated) ||
            !number(lookup(tuple, "[1]"), JSONString, &value) ||
            evaluated <= 0 || evaluated > 4294967295.0 ||
            (pair->seen && evaluated != pair->evaluated) ||
            (observed ? (value <= 0 || value > evaluated) : (value < 0 || value > 100))) {
            pair->invalid = true;
            continue;
        }
        pair->evaluated = evaluated;
        pair->seen |= bit;
        if (observed) {
            pair->observed = value;
        } else {
            pair->value = value;
        }
    }
    for (unsigned n = 0; n < NODE_COUNT; ++n) {
        for (unsigned m = 0; m < METRIC_COUNT; ++m) {
            Pair p = pairs[n][m];
            Result *result = &out->items[n][m];
            result->status = p.invalid ? FETCH_INVALID : p.seen == 3 ? FETCH_OK : FETCH_EMPTY;
            if (result->status == FETCH_OK) {
                result->sample = (MetricSample){
                    .hundredths = (uint16_t)(p.value * 100 + 0.5),
                    .observed_ms = (uint64_t)(p.observed * 1000 + 0.5),
                    .evaluated_ms = (uint64_t)(p.evaluated * 1000 + 0.5),
                };
            }
        }
    }
    return FETCH_OK;
}

static bool label(Value v, char *out, size_t capacity)
{
    if (v.type != JSONString || !v.size) return false;
    size_t n = 0;
    for (size_t i = 0; i < v.size && n < capacity - 1; ++i) {
        unsigned char c = v.data[i];
        if (c == '\\' && i + 1 < v.size) {
            c = v.data[++i];
            if (c == 'u') i += 4;
            if (c != '\\' && c != '"' && c != '/') c = '?';
        }
        out[n++] = c >= 32 && c <= 126 ? c : '?';
    }
    out[n] = 0;
    return n > 0;
}

static bool activity_label(Value v, char *out, size_t capacity)
{
    if (v.type != JSONString) return false;
    // Strip /nix/store/<32-character hash>- and .drv before limiting the UART field.
    if (v.size > 44 && !memcmp(v.data, "/nix/store/", 11) && v.data[43] == '-') {
        v.data += 44;
        v.size -= 44;
    }
    if (v.size > 4 && !memcmp(v.data + v.size - 4, ".drv", 4)) {
        v.size -= 4;
    }
    return label(v, out, capacity);
}

FetchStatus prom_parse_ci(const char *body, size_t size, CiSnapshot *out)
{
    if (!size) return FETCH_EMPTY;
    if (size > CI_BODY_LIMIT) return FETCH_TOO_LARGE;
    Value rows = vector(body, size);
    if (rows.type != JSONArray) return FETCH_INVALID;

    CiSnapshot ci = {.status = FETCH_OK};
    bool got_total = false;
    unsigned count = 0;
    for (unsigned i = 0; ; ++i) {
        char path[12];
        snprintf(path, sizeof(path), "[%u]", i);
        Value row = lookup(rows, path);
        if (!row.data) break;
        Value metric = lookup(row, "metric");
        Value tuple = lookup(row, "value");
        double value, evaluated;
        if (i > CI_LIMIT || metric.type != JSONObject || tuple.type != JSONArray ||
            lookup(tuple, "[2]").data || !number(lookup(tuple, "[0]"), JSONNumber, &evaluated) ||
            evaluated <= 0 || !number(lookup(tuple, "[1]"), JSONString, &value) || value < 0) {
            return FETCH_INVALID;
        }
        if (metric.size == 2) { // Unlabeled total, including zero when idle.
            if (got_total || value > UINT16_MAX || value != (uint16_t)value) return FETCH_INVALID;
            ci.total = (uint16_t)value;
            got_total = true;
            continue;
        }
        CiTask task = {0};
        double run, attempt;
        if (count == CI_LIMIT || value > UINT32_MAX - 60 ||
            !number(lookup(metric, "run_number"), JSONString, &run) ||
            run < 1 || run > UINT32_MAX || run != (uint32_t)run ||
            !number(lookup(metric, "attempt"), JSONString, &attempt) ||
            attempt < 1 || attempt > UINT16_MAX || attempt != (uint16_t)attempt ||
            !label(lookup(metric, "ci_job"), task.job, sizeof(task.job)) ||
            !label(lookup(metric, "kind"), task.kind, sizeof(task.kind)) ||
            !activity_label(lookup(metric, "activity"), task.activity, sizeof(task.activity))) {
            return FETCH_INVALID;
        }
        task.run = run;
        task.attempt = attempt;
        task.elapsed_s = value;
        unsigned pos = count++;
        while (pos && ci.tasks[pos - 1].elapsed_s < task.elapsed_s) {
            ci.tasks[pos] = ci.tasks[pos - 1];
            --pos;
        }
        ci.tasks[pos] = task;
    }
    if (!got_total && !count) return FETCH_EMPTY;
    if (!got_total || count != ci_count(&ci)) return FETCH_INVALID;
    *out = ci;
    return FETCH_OK;
}

FetchStatus forgejo_parse_latest_run(const char *body, size_t size, CiRun *out)
{
    if (!size) return FETCH_EMPTY;
    if (size > CI_BODY_LIMIT) return FETCH_TOO_LARGE;
    Value root = {body, size, JSONObject};
    if (JSON_Validate(body, size) != JSONSuccess) return FETCH_INVALID;
    Value runs = lookup(root, "workflow_runs");
    if (runs.type != JSONArray) return FETCH_INVALID;
    Value latest = lookup(runs, "[0]");
    if (!latest.data) return FETCH_EMPTY;
    double run;
    Value status = lookup(latest, "status");
    if (!number(lookup(latest, "index_in_repo"), JSONNumber, &run) ||
        run < 1 || run > UINT32_MAX || run != (uint32_t)run ||
        status.type != JSONString || !status.size) return FETCH_INVALID;
    static const struct {
        const char *name;
        CiRunStatus status;
    } statuses[] = {
        {"success", CI_RUN_SUCCESS}, {"failure", CI_RUN_FAILURE},
        {"running", CI_RUN_RUNNING}, {"in_progress", CI_RUN_RUNNING},
        {"waiting", CI_RUN_WAITING}, {"queued", CI_RUN_WAITING},
        {"pending", CI_RUN_WAITING}, {"requested", CI_RUN_WAITING},
        {"cancelled", CI_RUN_CANCELLED}, {"canceled", CI_RUN_CANCELLED},
        {"skipped", CI_RUN_SKIPPED}, {"blocked", CI_RUN_BLOCKED},
    };
    *out = (CiRun){.number = run, .status = CI_RUN_UNKNOWN};
    for (unsigned i = 0; i < sizeof(statuses) / sizeof(statuses[0]); ++i) {
        if (equals(status, statuses[i].name)) {
            out->status = statuses[i].status;
            break;
        }
    }
    return FETCH_OK;
}
