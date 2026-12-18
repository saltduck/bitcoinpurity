/* Bitcoin Purity unit tests for the upstream-derived DATUM C subsystem.
 *
 * The nbits_to_target cases are taken from OCEAN-xyz/datum_gateway commit
 * 53971f5 (src/datum_utils_tests.c); the roundDownToPowerOfTwo_64 case covers
 * upstream commit 4c323f6. Both are MIT licensed; see ../LICENSE.
 */

#ifndef _WIN32
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>

static bool simulate_thread_failure;
static int test_pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*start)(void*), void* arg)
{
    return simulate_thread_failure ? EAGAIN : pthread_create(thread, attr, start, arg);
}
#define pthread_create test_pthread_create
#endif
#include "datum_thread.h"
#ifndef _WIN32
#undef pthread_create
#endif

#include "datum_embedded.h"
#include "datum_jsonrpc.h"
#include "datum_stratum.h"
#include "datum_stratum_dupes.h"
#include "datum_utils.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void datum_stratum_dupes_tests(void);

/* The node normally provides these from src/mining/datum_bridge.cpp. */
void datum_bridge_log(int level, const char* message)
{
    (void)level;
    (void)message;
}

void datum_bridge_fatal_error(const char* message)
{
    fprintf(stderr, "datum fatal: %s\n", message);
    ++datum_test_failed;
}

static void datum_utils_tests_nbits_to_target_(const uint32_t nbits, const bool expect_ok, const uint8_t* const expected, const unsigned int line)
{
    static const uint8_t zero[32] = {0};
    uint8_t target[32];

    memset(target, 0xaa, sizeof(target));
    datum_test_(nbits_to_target(nbits, target) == expect_ok, "nbits_to_target(nbits, target) == expect_ok", line, __func__);
    datum_test_(memcmp(target, expect_ok ? expected : zero, sizeof(target)) == 0, "memcmp(target, expected, 32) == 0", line, __func__);
}
#define nbits_ok(nbits, ...) datum_utils_tests_nbits_to_target_(nbits, true, (const uint8_t[32]){__VA_ARGS__}, __LINE__)
#define nbits_bad(nbits) datum_utils_tests_nbits_to_target_(nbits, false, NULL, __LINE__)

static void datum_utils_tests_nbits_to_target(void)
{
    // Target bytes are little-endian.

    /* zero mantissa */
    nbits_bad(0x00000000);
    nbits_bad(0x03000000);
    nbits_bad(0x1d000000);
    nbits_bad(0x20000000);

    /* negative (sign bit set) */
    nbits_bad(0x03800000);
    nbits_bad(0x04800000);
    nbits_bad(0x1d800001);
    nbits_bad(0x1dffffff);
    nbits_bad(0x20800000);

    /* small exponents: shift truncates the value to zero */
    nbits_bad(0x007fffff);
    nbits_bad(0x0100ffff);
    nbits_bad(0x01000001);
    nbits_bad(0x020000ff);
    nbits_bad(0x02000001);

    /* small exponents: shift leaves a nonzero value */
    nbits_ok(0x01010000, [0] = 0x01);
    nbits_ok(0x01123456, [0] = 0x12);
    nbits_ok(0x02000100, [0] = 0x01);
    nbits_ok(0x02008000, [0] = 0x80);
    nbits_ok(0x02123456, [0] = 0x34, [1] = 0x12);
    nbits_ok(0x03000001, [0] = 0x01);
    nbits_ok(0x03123456, [0] = 0x56, [1] = 0x34, [2] = 0x12);
    nbits_ok(0x04123456, [1] = 0x56, [2] = 0x34, [3] = 0x12);

    /* typical value (genesis block) */
    nbits_ok(0x1d00ffff, [26] = 0xff, [27] = 0xff);

    /* regtest proof-of-work limit */
    nbits_ok(0x207fffff, [29] = 0xff, [30] = 0xff, [31] = 0x7f);

    /* exponent 32: any non-negative mantissa fits */
    nbits_ok(0x20000001, [29] = 0x01);
    nbits_ok(0x20010000, [31] = 0x01);

    /* exponent 33: mantissa must fit in 2 bytes */
    nbits_ok(0x21000001, [30] = 0x01);
    nbits_ok(0x2100ffff, [30] = 0xff, [31] = 0xff);
    nbits_bad(0x21010000);
    nbits_bad(0x217fffff);

    /* exponent 34: mantissa must fit in 1 byte */
    nbits_ok(0x22000001, [31] = 0x01);
    nbits_ok(0x220000ff, [31] = 0xff);
    nbits_bad(0x22000100);
    nbits_bad(0x22010000);

    /* exponent 35 and above: always overflows */
    nbits_bad(0x23000001);
    nbits_bad(0x230000ff);
    nbits_bad(0xff000001);
}

#undef nbits_ok
#undef nbits_bad

static void datum_utils_tests_round_down_to_power_of_two(void)
{
    datum_test(roundDownToPowerOfTwo_64(0) == 0);
    datum_test(roundDownToPowerOfTwo_64(1) == 1);
    datum_test(roundDownToPowerOfTwo_64(3) == 2);
    datum_test(roundDownToPowerOfTwo_64(4096) == 4096);
    datum_test(roundDownToPowerOfTwo_64(UINT64_MAX) == (1ULL << 63));
}

/* The submit path hands the dupe table a plain unsigned char[12], which need not be
 * eight-byte aligned. UBSan flags any load through a uint64_t or uint32_t cast here. */
static void datum_dupes_tests_misaligned_extranonce(void)
{
    T_DATUM_STRATUM_THREADPOOL_DATA* const thread_data = calloc(1, sizeof(*thread_data));
    if (!datum_test(thread_data != NULL)) return;
    /* datum_config is zeroed here, so the table gets its 16-entry floor. */
    datum_stratum_dupes_init(thread_data);

    unsigned char storage[16] = {0};
    unsigned char* const extranonce = storage + 1;
    for (int i = 0; i < 12; ++i) extranonce[i] = (unsigned char)(i + 1);

    datum_test(!datum_stratum_check_for_dupe(thread_data, 0x12345678, 1, 1000, 0, extranonce));
    datum_test(datum_stratum_check_for_dupe(thread_data, 0x12345678, 1, 1000, 0, extranonce));
    /* The last extranonce byte is part of the key. */
    extranonce[11] ^= 1;
    datum_test(!datum_stratum_check_for_dupe(thread_data, 0x12345678, 1, 1000, 0, extranonce));

    T_DATUM_STRATUM_DUPES* const dupes = thread_data->dupes;
    free(dupes->ptr);
    free(dupes);
    free(thread_data);
}

static void* mark_started(void* context)
{
    *(bool*)context = true;
    return NULL;
}

_Static_assert(_Generic(&global_latest_stratum_job_index, atomic_int*: 1, default: 0),
               "Job publication index must permit concurrent reads");

/* Authorization tracking while every slot of the table holds a source in cooldown. */
static void datum_security_tests_full_table(void)
{
    const uint64_t start = 1000000;
    bool tracked = false;
    char ip[32];

    datum_security_reset();
    for (unsigned int i = 0; i < DATUM_SECURITY_IP_SLOTS; ++i) {
        snprintf(ip, sizeof(ip), "10.1.%u.%u", i >> 8, i & 0xff);
        for (int j = 0; j < DATUM_AUTH_FAILURE_LIMIT; ++j) {
            datum_test(!datum_security_authorize(ip, start, false, &tracked));
        }
        datum_test(tracked);
    }
    datum_test(datum_security_source_in_cooldown("10.1.0.0", start + 1));

    /* A source without a slot is not in cooldown and authorizes on the shared allowance. */
    datum_test(!datum_security_source_in_cooldown("192.0.2.1", start + 1));
    datum_test(datum_security_authorize("192.0.2.1", start + 1, true, &tracked));
    datum_test(!tracked);
    /* Wrong credentials fail and use the allowance as well. */
    datum_test(!datum_security_authorize("192.0.2.2", start + 1, false, &tracked));
    datum_test(!tracked);
    for (int i = 2; i < (int)DATUM_AUTH_UNTRACKED_BURST; ++i) {
        datum_test(datum_security_authorize("192.0.2.3", start + 1, true, &tracked));
    }
    /* With the allowance used up, correct credentials are refused too. */
    datum_test(!datum_security_authorize("192.0.2.4", start + 1, true, &tracked));
    datum_test(!tracked);
    datum_test(!datum_security_source_in_cooldown("192.0.2.4", start + 1));

    /* The allowance refills with time. */
    for (int i = 0; i < (int)DATUM_AUTH_UNTRACKED_RATE; ++i) {
        datum_test(datum_security_authorize("192.0.2.4", start + 1001, true, &tracked));
    }
    datum_test(!datum_security_authorize("192.0.2.4", start + 1001, true, &tracked));

    /* Sources in cooldown keep their slots and stay refused. */
    datum_test(datum_security_source_in_cooldown("10.1.0.0", start + 1001));
    datum_test(!datum_security_authorize("10.1.3.255", start + 1001, true, &tracked));
    datum_test(tracked);

    /* Once a cooldown has ended, a new source gets a slot again. */
    datum_test(datum_security_authorize("192.0.2.4", start + DATUM_AUTH_COOLDOWN_MS, true, &tracked));
    datum_test(tracked);
    datum_test(datum_security_source_in_cooldown("10.1.3.255", start + DATUM_AUTH_COOLDOWN_MS));

    datum_security_reset();
}

static void datum_stratum_stop_before_first_job(void)
{
    // Run only the Stratum worker, so no template can race the stop request.
    if (!datum_test(curl_global_init(CURL_GLOBAL_ALL) == CURLE_OK)) return;
    datum_config.stratum_v1_max_threads = 2;
    datum_config.stratum_v1_max_clients_per_thread = 3;
    datum_config.stratum_v1_max_clients = 6;
    datum_embedded_request_stop();
    datum_test(global_latest_stratum_job_index < 0);

    // LSan checks that the unpublished app and all its buffers are released.
    datum_stratum_v1_socket_server(NULL);
    datum_test(global_stratum_app == NULL);
    datum_embedded_stop(); // Join the submitblock worker started by Stratum.
    curl_global_cleanup();
}

int main(void)
{
    datum_test(datum_rpc_can_append(DATUM_RPC_RESPONSE_LIMIT - 1, 1));
    datum_test(!datum_rpc_can_append(DATUM_RPC_RESPONSE_LIMIT, 1));
    datum_test(!datum_rpc_can_append(SIZE_MAX, 2));
    struct datum_optional_thread thread = {0};
    bool ran = false;
    datum_optional_thread_join(&thread);
#ifndef _WIN32
    simulate_thread_failure = true;
    datum_test(datum_optional_thread_start(&thread, mark_started, &ran) == EAGAIN);
    datum_test(!thread.started);
    datum_optional_thread_join(&thread);
    datum_test(!ran);
    simulate_thread_failure = false;
#endif
    datum_test(datum_optional_thread_start(&thread, mark_started, &ran) == 0);
    datum_optional_thread_join(&thread);
    datum_test(ran && !thread.started);
    datum_optional_thread_join(&thread);
    datum_utils_init();

    datum_utils_tests_nbits_to_target();
    datum_utils_tests_round_down_to_power_of_two();
    datum_dupes_tests_misaligned_extranonce();
    datum_security_tests_full_table();
    datum_stratum_dupes_tests();
    datum_stratum_stop_before_first_job();

    if (datum_test_failed) {
        fprintf(stderr, "%u DATUM test assertion(s) failed\n", datum_test_failed);
        return 1;
    }
    printf("All DATUM tests passed\n");
    return 0;
}
