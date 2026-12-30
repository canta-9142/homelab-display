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
    Value root = {body, size, JSONObject};
    if (JSON_Validate(body, size) != JSONSuccess ||
        !equals(lookup(root, "status"), "success") ||
        !equals(lookup(root, "data.resultType"), "vector")) {
        return FETCH_INVALID;
    }
    Value rows = lookup(root, "data.result");
    if (rows.type != JSONArray) {
        return FETCH_INVALID;
    }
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
