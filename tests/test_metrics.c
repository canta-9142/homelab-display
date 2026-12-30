#include "prometheus.h"

#include <assert.h>
#include <string.h>

#define VECTOR(rows) "{\"status\":\"success\",\"data\":{\"resultType\":\"vector\",\"result\":[" rows "]}}"
#define ITEM(id, field, value) "{\"metric\":{\"instance\":\"" id "\",\"field\":\"" field "\"}," \
                               "\"value\":[1798562206.437,\"" value "\"]}"
#define ROW(field, value) ITEM("ryzen", field, value)
#define NODE_ROWS(id, cpu, mem) ITEM(id, "memory", mem) "," ITEM(id, "observed", "1798562188") "," \
                                ITEM(id, "memory_observed", "1798562189") "," ITEM(id, "cpu", cpu)
#define OBS ROW("observed", "1798562188.404")
#define CPU ROW("cpu", "1.532772100844082")
#define BOTH VECTOR(CPU "," OBS)

static FetchStatus parse(const char *body, MetricSample *out)
{
    Readings readings = {0};
    FetchStatus status = prom_parse(body, strlen(body), &readings);
    if (status != FETCH_OK) {
        return status;
    }
    Result result = readings.items[0][METRIC_CPU];
    if (result.status == FETCH_OK) {
        *out = result.sample;
    }
    return result.status;
}

#define TOTAL(n) "{\"metric\":{},\"value\":[123,\"" n "\"]}"
#define ACTIVITY(name, n) "{\"metric\":{\"run_number\":\"427\",\"ci_job\":\"build-and-publish\"," \
                          "\"attempt\":\"2\",\"kind\":\"build\",\"activity\":\"" name \
                          "\"},\"value\":[123,\"" n "\"]}"
#define STORE "/nix/store/0123456789abcdef0123456789abcdef-"
#define TASK(n) ACTIVITY(STORE "linux-6.18.22.drv", n)
#define CI_PARSE(json) prom_parse_ci(json, sizeof(json) - 1, &ci)

static void test_ci(void)
{
    CiSnapshot ci;
    assert(CI_PARSE(VECTOR("")) == FETCH_EMPTY);
    assert(CI_PARSE(VECTOR(TOTAL("0"))) == FETCH_OK && ci.total == 0);
    assert(CI_PARSE(VECTOR(TASK("2.1") "," TASK("123.9") "," TOTAL("2"))) == FETCH_OK);
    const CiTask *t = ci.tasks;
    assert(ci.total == 2 && t->run == 427 && t->attempt == 2 && t->elapsed_s == 123);
    assert(!strcmp(t->activity, "linux-6.18.22") && !strcmp(t->job, "build-and-publish"));
    assert(ci.tasks[1].elapsed_s == 2);
    assert(CI_PARSE(VECTOR(TOTAL("2") "," TASK("1"))) == FETCH_INVALID);
    assert(CI_PARSE(VECTOR(TOTAL("0") "," TOTAL("0"))) == FETCH_INVALID);
    assert(CI_PARSE(VECTOR(TOTAL("1") "," TASK("NaN"))) == FETCH_INVALID);
    assert(CI_PARSE(VECTOR(TOTAL("1") "," TASK("-1"))) == FETCH_INVALID);
    assert(CI_PARSE(VECTOR(TASK("3"))) == FETCH_INVALID);
    assert(CI_PARSE(VECTOR(TOTAL("65536"))) == FETCH_INVALID);
    assert(CI_PARSE(VECTOR(TOTAL("1.5"))) == FETCH_INVALID);
    assert(CI_PARSE(VECTOR(CPU)) == FETCH_INVALID);
    assert(prom_parse_ci("", CI_BODY_LIMIT + 1, &ci) == FETCH_TOO_LARGE);
    assert(ci.total == 2);
    assert(CI_PARSE(VECTOR(TOTAL("4") "," ACTIVITY("foo-bar-1.2.drv", "4") ","
                           ACTIVITY(STORE "pkg-1.0", "3") "," ACTIVITY("a.drv.log", "2") ","
                           ACTIVITY("nix build", "1"))) == FETCH_OK);
    assert(!strcmp(ci.tasks[0].activity, "foo-bar-1.2"));
    assert(!strcmp(ci.tasks[1].activity, "pkg-1.0"));
    assert(!strcmp(ci.tasks[2].activity, "a.drv.log"));
    assert(!strcmp(ci.tasks[3].activity, "nix build"));
#define FOUR_TASKS TASK("1") "," TASK("2") "," TASK("3") "," TASK("4")
    assert(CI_PARSE(VECTOR(TOTAL("23") "," FOUR_TASKS "," FOUR_TASKS "," FOUR_TASKS)) == FETCH_OK);
    assert(ci.total == 23 && ci_count(&ci) == CI_LIMIT && ci.tasks[0].elapsed_s == 4);
    assert(CI_PARSE(VECTOR(TOTAL("13") "," FOUR_TASKS "," FOUR_TASKS "," FOUR_TASKS "," TASK("5"))) == FETCH_INVALID);
}

static void test_latest_run(void)
{
    const char response[] = "{\"workflow_runs\":[{\"index_in_repo\":436,\"status\":\"success\"}]}";
    CiRun run = {0};
    assert(forgejo_parse_latest_run(response, sizeof(response) - 1, &run) == FETCH_OK);
    assert(run.number == 436 && run.status == CI_RUN_SUCCESS);
    const char empty[] = "{\"workflow_runs\":[]}";
    assert(forgejo_parse_latest_run(empty, sizeof(empty) - 1, &run) == FETCH_EMPTY);
}

int main(void)
{
    test_latest_run();
    test_ci();
    MetricSample sample;
    MetricState state = {0};
    assert(state.status == FETCH_PENDING && !state.has_sample);
    assert(!metric_is_stale(&state, 100000, 90000));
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
    Readings r = {0};
    assert(prom_parse(BOTH, PROM_BODY_LIMIT + 1, &r) == FETCH_TOO_LARGE);
    const char full[] = VECTOR(NODE_ROWS("cubiea5e", "7.14", "50.26") ","
                               NODE_ROWS("ryzen", "4.86", "19.27") ","
                               NODE_ROWS("rock3b", "25.72", "19.97"));
    assert(prom_parse(full, strlen(full), &r) == FETCH_OK);
    const unsigned expected[][METRIC_COUNT] = {{486, 1927}, {2572, 1997}, {714, 5026}};
    for (int n = 0; n < NODE_COUNT; ++n) {
        for (int m = 0; m < METRIC_COUNT; ++m) {
            assert(r.items[n][m].status == FETCH_OK);
            assert(r.items[n][m].sample.hundredths == expected[n][m]);
            assert(r.items[n][m].sample.observed_ms == 1798562188000ULL + 1000 * m);
        }
    }
    assert(parse(VECTOR(ITEM("other", "cpu", "4.2")), &sample) == FETCH_INVALID);
    const char multi[] = VECTOR(OBS "," ROW("memory", "43.01") "," CPU ","
                                ROW("memory_observed", "1798562188.404"));
    assert(prom_parse(multi, strlen(multi), &r) == FETCH_OK);
    assert(r.items[0][METRIC_MEMORY].status == FETCH_OK);
    assert(r.items[0][METRIC_MEMORY].sample.hundredths == 4301);
    assert(r.items[1][METRIC_CPU].status == FETCH_EMPTY);
    const char partial[] = VECTOR(OBS "," ROW("memory", "NaN") "," CPU);
    assert(prom_parse(partial, strlen(partial), &r) == FETCH_OK);
    assert(r.items[0][METRIC_MEMORY].status == FETCH_INVALID);
    assert(r.items[0][METRIC_CPU].status == FETCH_OK);

    assert(parse(VECTOR(OBS "," CPU), &sample) == FETCH_OK);
    assert(sample.hundredths == 153 && sample.observed_ms == 1798562188404ULL);
    assert(sample.evaluated_ms == 1798562206437ULL);
    metric_update(&state, UINT32_MAX - 999, FETCH_OK, &sample);
    assert(metric_age_ms(&state, 0) == 19033);
    metric_update(&state, 29000, FETCH_OK, &sample);
    assert(metric_age_ms(&state, 29000) == 48033);
    metric_update(&state, 59000, FETCH_TIMEOUT, NULL);
    assert(state.status == FETCH_TIMEOUT && !metric_is_stale(&state, 59000, 90000));
    metric_update(&state, 89000, parse(VECTOR(""), &sample), NULL);
    assert(state.status == FETCH_EMPTY && metric_is_stale(&state, 89000, 90000));
    metric_update(&state, 119000, parse("{", &sample), NULL);
    assert(state.status == FETCH_INVALID && state.sample.hundredths == 153);
    assert(parse(VECTOR(ROW("cpu", "0") "," ROW("observed", "1798562206")), &sample) == FETCH_OK);
    metric_update(&state, 149000, FETCH_OK, &sample);
    assert(state.has_sample && state.status == FETCH_OK && state.sample.hundredths == 0);
    assert(!metric_is_stale(&state, 149000, 90000));
    assert(parse(BOTH, &sample) == FETCH_OK);
    metric_update(&state, 150000, FETCH_OK, &sample);
    assert(state.status == FETCH_INVALID && state.sample.hundredths == 0);
    metric_update(&state, 239000, FETCH_NETWORK, NULL);
    assert(metric_is_stale(&state, 239000, 90000));
    metric_update(&state, 238999, FETCH_TIMEOUT, NULL);
    assert(metric_age_ms(&state, 238999) == UINT32_MAX);
}
