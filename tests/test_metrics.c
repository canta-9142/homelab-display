#include "prometheus.h"

#include <assert.h>
#include <string.h>

#define VECTOR(rows) "{\"status\":\"success\",\"data\":{\"resultType\":\"vector\",\"result\":[" rows "]}}"
#define ROW(field, value) "{\"metric\":{\"instance\":\"ryzen\",\"field\":\"" field "\"}," \
                          "\"value\":[1798562206.437,\"" value "\"]}"
#define OBS ROW("observed", "1798562188.404")
#define CPU ROW("cpu", "1.532772100844082")
#define BOTH VECTOR(CPU "," OBS)

static FetchStatus parse(const char *body, CpuSample *out)
{
    return prom_parse(body, strlen(body), "ryzen", out);
}

int main(void)
{
    CpuSample sample;
    CpuState state = {0};
    assert(state.status == FETCH_PENDING && !state.has_sample);
    assert(!cpu_is_stale(&state, 100000, 90000));
    assert(parse("", &sample) == FETCH_EMPTY);
    assert(parse(VECTOR(""), &sample) == FETCH_EMPTY);
    assert(parse(VECTOR(CPU), &sample) == FETCH_EMPTY);
    assert(parse("{", &sample) == FETCH_INVALID);
    assert(parse(BOTH "x", &sample) == FETCH_INVALID);
    assert(parse("{\"status\":\"error\"}", &sample) == FETCH_INVALID);
    assert(parse(VECTOR(CPU "," CPU), &sample) == FETCH_INVALID);
    assert(parse(VECTOR(CPU "," OBS "," CPU), &sample) == FETCH_INVALID);
    assert(parse(VECTOR(ROW("cpu", "NaN") "," OBS), &sample) == FETCH_INVALID);
    assert(parse(VECTOR(ROW("cpu", "-1") "," OBS), &sample) == FETCH_INVALID);
    assert(parse(VECTOR(ROW("cpu", "1e1000") "," OBS), &sample) == FETCH_INVALID);
    assert(parse(VECTOR("null," OBS), &sample) == FETCH_INVALID);
    assert(parse(VECTOR(ROW("cpu", "101") "," OBS), &sample) == FETCH_INVALID);
    assert(parse(VECTOR(ROW("observed", "1798562207") "," CPU), &sample) == FETCH_INVALID);
    assert(prom_parse(BOTH, strlen(BOTH), "rock3b", &sample) == FETCH_INVALID);
    assert(prom_parse(BOTH, PROM_BODY_LIMIT + 1, "ryzen", &sample) == FETCH_TOO_LARGE);

    assert(parse(VECTOR(OBS "," CPU), &sample) == FETCH_OK);
    assert(sample.cpu_hundredths == 153 && sample.observed_ms == 1798562188404ULL);
    assert(sample.evaluated_ms == 1798562206437ULL);
    cpu_update(&state, UINT32_MAX - 999, FETCH_OK, &sample);
    assert(cpu_age_ms(&state, 0) == 19033);
    cpu_update(&state, 29000, FETCH_OK, &sample);
    assert(cpu_age_ms(&state, 29000) == 48033);
    cpu_update(&state, 59000, FETCH_TIMEOUT, NULL);
    assert(state.status == FETCH_TIMEOUT && !cpu_is_stale(&state, 59000, 90000));
    cpu_update(&state, 89000, parse(VECTOR(""), &sample), NULL);
    assert(state.status == FETCH_EMPTY && cpu_is_stale(&state, 89000, 90000));
    cpu_update(&state, 119000, parse("{", &sample), NULL);
    assert(state.status == FETCH_INVALID && state.sample.cpu_hundredths == 153);
    assert(parse(VECTOR(ROW("cpu", "0") "," ROW("observed", "1798562206")), &sample) == FETCH_OK);
    cpu_update(&state, 149000, FETCH_OK, &sample);
    assert(state.has_sample && state.status == FETCH_OK && state.sample.cpu_hundredths == 0);
    assert(!cpu_is_stale(&state, 149000, 90000));
    assert(parse(BOTH, &sample) == FETCH_OK);
    cpu_update(&state, 150000, FETCH_OK, &sample);
    assert(state.status == FETCH_INVALID && state.sample.cpu_hundredths == 0);
    cpu_update(&state, 239000, FETCH_NETWORK, NULL);
    assert(cpu_is_stale(&state, 239000, 90000));
    cpu_update(&state, 238999, FETCH_TIMEOUT, NULL);
    assert(cpu_age_ms(&state, 238999) == UINT32_MAX);
}
