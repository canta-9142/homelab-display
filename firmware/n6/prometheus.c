#include "prometheus.h"

#include <math.h>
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

FetchStatus prom_parse(const char *body, size_t size, const char *instance, CpuSample *sample)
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
    if (rows.type != JSONArray || lookup(rows, "[2]").data) {
        return FETCH_INVALID;
    }

    // One PromQL evaluation returns two named rows, in either order.
    double cpu = -1, observed = -1, evaluated = 0;
    for (unsigned i = 0; i < 2; ++i) {
        Value row = lookup(rows, i ? "[1]" : "[0]");
        if (!row.data) {
            return FETCH_EMPTY;
        }
        Value field = lookup(row, "metric.field");
        Value pair = lookup(row, "value");
        double timestamp, value;
        if (!equals(lookup(row, "metric.instance"), instance) ||
            pair.type != JSONArray || lookup(pair, "[2]").data ||
            !number(lookup(pair, "[0]"), JSONNumber, &timestamp) ||
            !number(lookup(pair, "[1]"), JSONString, &value) ||
            timestamp <= 0 || timestamp > 4294967295.0 ||
            (i && timestamp != evaluated)) {
            return FETCH_INVALID;
        }
        evaluated = timestamp;
        if (equals(field, "cpu") && cpu < 0 && value >= 0 && value <= 100) {
            cpu = value;
        } else if (equals(field, "observed") && observed < 0 && value > 0 && value <= evaluated) {
            observed = value;
        } else {
            return FETCH_INVALID;
        }
    }
    *sample = (CpuSample){
        .cpu_hundredths = (uint16_t)(cpu * 100 + 0.5),
        .observed_ms = (uint64_t)(observed * 1000 + 0.5),
        .evaluated_ms = (uint64_t)(evaluated * 1000 + 0.5),
    };
    return FETCH_OK;
}
