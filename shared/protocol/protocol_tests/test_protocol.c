#include "breathtrack_can.h"

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static unsigned long g_checks;
static unsigned long g_failures;

static void check_true_impl(int condition, const char *expression, const char *file, int line)
{
    ++g_checks;
    if (!condition) {
        ++g_failures;
        (void)fprintf(stderr, "%s:%d: check failed: %s\n", file, line, expression);
    }
}

static void check_result_impl(bt_can_result_t expected, bt_can_result_t actual,
                              const char *expression, const char *file, int line)
{
    ++g_checks;
    if (expected != actual) {
        ++g_failures;
        (void)fprintf(stderr, "%s:%d: %s returned %d, expected %d\n",
                      file, line, expression, (int)actual, (int)expected);
    }
}

static void check_u_impl(uint64_t expected, uint64_t actual,
                         const char *expression, const char *file, int line)
{
    ++g_checks;
    if (expected != actual) {
        ++g_failures;
        (void)fprintf(stderr, "%s:%d: %s was %llu, expected %llu\n",
                      file, line, expression,
                      (unsigned long long)actual, (unsigned long long)expected);
    }
}

static void check_i_impl(int64_t expected, int64_t actual,
                         const char *expression, const char *file, int line)
{
    ++g_checks;
    if (expected != actual) {
        ++g_failures;
        (void)fprintf(stderr, "%s:%d: %s was %lld, expected %lld\n",
                      file, line, expression,
                      (long long)actual, (long long)expected);
    }
}

#define CHECK_TRUE(value) \
    check_true_impl((value) ? 1 : 0, #value, __FILE__, __LINE__)
#define CHECK_RESULT(expected, expression) \
    check_result_impl((expected), (expression), #expression, __FILE__, __LINE__)
#define CHECK_U(expected, expression) \
    check_u_impl((uint64_t)(expected), (uint64_t)(expression), #expression, __FILE__, __LINE__)
#define CHECK_I(expected, expression) \
    check_i_impl((int64_t)(expected), (int64_t)(expression), #expression, __FILE__, __LINE__)

static void check_frame(const char *name, const bt_can_frame_t *frame,
                        uint16_t expected_id, const uint8_t expected_data[BT_CAN_FRAME_LENGTH])
{
    unsigned int index;

    CHECK_U(expected_id, frame->id);
    CHECK_U(BT_CAN_FRAME_LENGTH, frame->length);
    for (index = 0u; index < BT_CAN_FRAME_LENGTH; ++index) {
        ++g_checks;
        if (frame->data[index] != expected_data[index]) {
            ++g_failures;
            (void)fprintf(stderr,
                          "%s byte %u was 0x%02X, expected 0x%02X\n",
                          name, index, frame->data[index], expected_data[index]);
        }
    }
}

static void test_id_helpers(void)
{
    uint8_t hub;
    uint8_t port;
    uint8_t type;
    uint8_t global_id = 0u;
    uint16_t id = 0u;

    for (hub = 0u; hub < BT_CAN_HUB_COUNT; ++hub) {
        for (port = 0u; port < BT_CAN_PORT_COUNT; ++port) {
            CHECK_RESULT(BT_CAN_OK, bt_can_global_sensor_id(hub, port, &global_id));
            CHECK_U((uint8_t)(hub * BT_CAN_PORT_COUNT + port), global_id);

            for (type = 0u; type < BT_CAN_SENSOR_TYPE_COUNT; ++type) {
                uint16_t expected = (uint16_t)(BT_CAN_ID_SENSOR_BASE
                                      + (uint16_t)hub * BT_CAN_HUB_ID_STRIDE
                                      + (uint16_t)port * BT_CAN_PORT_ID_STRIDE
                                      + type);
                CHECK_RESULT(BT_CAN_OK, bt_can_sensor_id(hub, port, type, &id));
                CHECK_U(expected, id);
            }
        }
    }

    CHECK_RESULT(BT_CAN_E_NULL, bt_can_global_sensor_id(0u, 0u, NULL));
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_global_sensor_id(BT_CAN_HUB_COUNT, 0u, &global_id));
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_global_sensor_id(0u, BT_CAN_PORT_COUNT, &global_id));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_sensor_id(0u, 0u, 0u, NULL));
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_sensor_id(BT_CAN_HUB_COUNT, 0u, 0u, &id));
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_sensor_id(0u, BT_CAN_PORT_COUNT, 0u, &id));
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_sensor_id(0u, 0u, BT_CAN_SENSOR_TYPE_COUNT, &id));
}

static int expected_route(uint16_t id, bt_can_route_t *route)
{
    uint16_t offset;
    uint16_t within_hub;

    route->kind = BT_CAN_KIND_INVALID;
    route->hub_id = BT_CAN_NO_HUB;
    route->port_id = BT_CAN_NO_PORT;
    route->sensor_type = BT_CAN_SENSOR_RESERVED;

    switch (id) {
    case BT_CAN_ID_SYNC:
        route->kind = BT_CAN_KIND_SYNC;
        return 1;
    case BT_CAN_ID_START:
        route->kind = BT_CAN_KIND_START;
        return 1;
    case BT_CAN_ID_STOP:
        route->kind = BT_CAN_KIND_STOP;
        return 1;
    case BT_CAN_ID_STATUS_REQUEST:
        route->kind = BT_CAN_KIND_STATUS_REQUEST;
        return 1;
    default:
        break;
    }

    if (id >= BT_CAN_ID_CONFIG_BASE && id < BT_CAN_ID_CONFIG_BASE + BT_CAN_HUB_COUNT) {
        route->kind = BT_CAN_KIND_CONFIG;
        route->hub_id = (uint8_t)(id - BT_CAN_ID_CONFIG_BASE);
        return 1;
    }
    if (id >= BT_CAN_ID_HEARTBEAT_BASE && id < BT_CAN_ID_HEARTBEAT_BASE + BT_CAN_HUB_COUNT) {
        route->kind = BT_CAN_KIND_HEARTBEAT;
        route->hub_id = (uint8_t)(id - BT_CAN_ID_HEARTBEAT_BASE);
        return 1;
    }
    if (id >= BT_CAN_ID_ANCHOR_BASE && id < BT_CAN_ID_ANCHOR_BASE + BT_CAN_HUB_COUNT) {
        route->kind = BT_CAN_KIND_ANCHOR;
        route->hub_id = (uint8_t)(id - BT_CAN_ID_ANCHOR_BASE);
        return 1;
    }
    if (id >= BT_CAN_ID_EVENT_BASE && id < BT_CAN_ID_EVENT_BASE + BT_CAN_HUB_COUNT) {
        route->kind = BT_CAN_KIND_EVENT;
        route->hub_id = (uint8_t)(id - BT_CAN_ID_EVENT_BASE);
        return 1;
    }
    if (id >= BT_CAN_ID_ACK_BASE && id < BT_CAN_ID_ACK_BASE + BT_CAN_HUB_COUNT) {
        route->kind = BT_CAN_KIND_ACK;
        route->hub_id = (uint8_t)(id - BT_CAN_ID_ACK_BASE);
        return 1;
    }

    if (id < BT_CAN_ID_SENSOR_BASE || id > BT_CAN_MAX_SENSOR_ID) {
        return 0;
    }

    offset = (uint16_t)(id - BT_CAN_ID_SENSOR_BASE);
    route->hub_id = (uint8_t)(offset / BT_CAN_HUB_ID_STRIDE);
    within_hub = (uint16_t)(offset % BT_CAN_HUB_ID_STRIDE);
    if (route->hub_id >= BT_CAN_HUB_COUNT
        || within_hub >= (uint16_t)(BT_CAN_PORT_COUNT * BT_CAN_PORT_ID_STRIDE)) {
        route->hub_id = BT_CAN_NO_HUB;
        return 0;
    }

    route->kind = BT_CAN_KIND_SENSOR;
    route->port_id = (uint8_t)(within_hub / BT_CAN_PORT_ID_STRIDE);
    route->sensor_type = (uint8_t)(within_hub % BT_CAN_PORT_ID_STRIDE);
    return 1;
}

static void test_exhaustive_id_routing(void)
{
    uint16_t id;

    for (id = 0u; id <= BT_CAN_MAX_STANDARD_ID; ++id) {
        bt_can_route_t expected;
        bt_can_route_t actual;
        int valid = expected_route(id, &expected);
        bt_can_result_t result = bt_can_decode_id(id, &actual);

        if (valid) {
            CHECK_RESULT(BT_CAN_OK, result);
            CHECK_U(expected.kind, actual.kind);
            CHECK_U(expected.hub_id, actual.hub_id);
            CHECK_U(expected.port_id, actual.port_id);
            CHECK_U(expected.sensor_type, actual.sensor_type);
        } else {
            CHECK_RESULT(BT_CAN_E_ID, result);
        }
    }

    CHECK_RESULT(BT_CAN_E_NULL, bt_can_decode_id(BT_CAN_ID_SYNC, NULL));
    {
        bt_can_route_t route;
        CHECK_RESULT(BT_CAN_E_ID,
                     bt_can_decode_id((uint16_t)(BT_CAN_MAX_STANDARD_ID + 1u), &route));
    }
}

typedef struct {
    uint16_t id;
    bt_can_result_t result;
    bt_can_kind_t kind;
    uint8_t hub_id;
    uint8_t port_id;
    uint8_t sensor_type;
} literal_route_case_t;

static void test_literal_identifier_boundaries(void)
{
    /* These values are deliberately literal rather than derived from protocol
     * constants. They protect the published wire map from a matching error in
     * both the implementation and the formula-based exhaustive test above. */
    static const literal_route_case_t cases[] = {
        { 0x000u, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x01Fu, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x020u, BT_CAN_OK, BT_CAN_KIND_SYNC, 0xFFu, 0xFFu, 7u },
        { 0x021u, BT_CAN_OK, BT_CAN_KIND_START, 0xFFu, 0xFFu, 7u },
        { 0x022u, BT_CAN_OK, BT_CAN_KIND_STOP, 0xFFu, 0xFFu, 7u },
        { 0x023u, BT_CAN_OK, BT_CAN_KIND_STATUS_REQUEST, 0xFFu, 0xFFu, 7u },
        { 0x024u, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x02Fu, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x030u, BT_CAN_OK, BT_CAN_KIND_CONFIG, 0u, 0xFFu, 7u },
        { 0x033u, BT_CAN_OK, BT_CAN_KIND_CONFIG, 3u, 0xFFu, 7u },
        { 0x034u, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x03Fu, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x040u, BT_CAN_OK, BT_CAN_KIND_HEARTBEAT, 0u, 0xFFu, 7u },
        { 0x043u, BT_CAN_OK, BT_CAN_KIND_HEARTBEAT, 3u, 0xFFu, 7u },
        { 0x044u, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x04Fu, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x050u, BT_CAN_OK, BT_CAN_KIND_ANCHOR, 0u, 0xFFu, 7u },
        { 0x053u, BT_CAN_OK, BT_CAN_KIND_ANCHOR, 3u, 0xFFu, 7u },
        { 0x054u, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x05Fu, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x060u, BT_CAN_OK, BT_CAN_KIND_EVENT, 0u, 0xFFu, 7u },
        { 0x063u, BT_CAN_OK, BT_CAN_KIND_EVENT, 3u, 0xFFu, 7u },
        { 0x064u, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x06Fu, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x070u, BT_CAN_OK, BT_CAN_KIND_ACK, 0u, 0xFFu, 7u },
        { 0x073u, BT_CAN_OK, BT_CAN_KIND_ACK, 3u, 0xFFu, 7u },
        { 0x074u, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x0FFu, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x100u, BT_CAN_OK, BT_CAN_KIND_SENSOR, 0u, 0u, 0u },
        { 0x105u, BT_CAN_OK, BT_CAN_KIND_SENSOR, 0u, 0u, 5u },
        { 0x107u, BT_CAN_OK, BT_CAN_KIND_SENSOR, 0u, 0u, 7u },
        { 0x108u, BT_CAN_OK, BT_CAN_KIND_SENSOR, 0u, 1u, 0u },
        { 0x115u, BT_CAN_OK, BT_CAN_KIND_SENSOR, 0u, 2u, 5u },
        { 0x117u, BT_CAN_OK, BT_CAN_KIND_SENSOR, 0u, 2u, 7u },
        { 0x118u, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x11Fu, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x120u, BT_CAN_OK, BT_CAN_KIND_SENSOR, 1u, 0u, 0u },
        { 0x137u, BT_CAN_OK, BT_CAN_KIND_SENSOR, 1u, 2u, 7u },
        { 0x138u, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x13Fu, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x140u, BT_CAN_OK, BT_CAN_KIND_SENSOR, 2u, 0u, 0u },
        { 0x157u, BT_CAN_OK, BT_CAN_KIND_SENSOR, 2u, 2u, 7u },
        { 0x158u, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x15Fu, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x160u, BT_CAN_OK, BT_CAN_KIND_SENSOR, 3u, 0u, 0u },
        { 0x175u, BT_CAN_OK, BT_CAN_KIND_SENSOR, 3u, 2u, 5u },
        { 0x177u, BT_CAN_OK, BT_CAN_KIND_SENSOR, 3u, 2u, 7u },
        { 0x178u, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x7FFu, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u },
        { 0x800u, BT_CAN_E_ID, BT_CAN_KIND_INVALID, 0u, 0u, 0u }
    };
    size_t index;

    for (index = 0u; index < sizeof(cases) / sizeof(cases[0]); ++index) {
        bt_can_route_t route = { BT_CAN_KIND_INVALID, 0u, 0u, 0u };
        bt_can_result_t result = bt_can_decode_id(cases[index].id, &route);

        CHECK_RESULT(cases[index].result, result);
        if (result == BT_CAN_OK) {
            CHECK_U(cases[index].kind, route.kind);
            CHECK_U(cases[index].hub_id, route.hub_id);
            CHECK_U(cases[index].port_id, route.port_id);
            CHECK_U(cases[index].sensor_type, route.sensor_type);
        }
    }
}

static void test_accuracy(void)
{
    uint8_t packed = 0u;
    uint8_t port0 = 0u;
    uint8_t port1 = 0u;
    uint8_t port2 = 0u;

    CHECK_RESULT(BT_CAN_OK, bt_can_pack_accuracy(0u, 1u, 2u, &packed));
    CHECK_U(0x24u, packed);
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_accuracy(packed, &port0, &port1, &port2));
    CHECK_U(0u, port0);
    CHECK_U(1u, port1);
    CHECK_U(2u, port2);

    CHECK_RESULT(BT_CAN_OK, bt_can_pack_accuracy(3u, 3u, 3u, &packed));
    CHECK_U(0x3Fu, packed);
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_pack_accuracy(4u, 0u, 0u, &packed));
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_pack_accuracy(0u, 4u, 0u, &packed));
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_pack_accuracy(0u, 0u, 4u, &packed));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_accuracy(0u, 0u, 0u, NULL));
    CHECK_RESULT(BT_CAN_E_RESERVED, bt_can_unpack_accuracy(0x40u, &port0, &port1, &port2));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_accuracy(0u, NULL, &port1, &port2));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_accuracy(0u, &port0, NULL, &port2));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_accuracy(0u, &port0, &port1, NULL));
}

static void test_sync(void)
{
    const uint8_t expected[8] = { 0x78u, 0x56u, 0x34u, 0x12u, 0xBCu, 0x9Au, 0x01u, 0x07u };
    bt_can_sync_t input = { UINT32_C(0x12345678), UINT16_C(0x9ABC), 0x07u };
    bt_can_sync_t output;
    bt_can_frame_t frame;

    CHECK_RESULT(BT_CAN_OK, bt_can_pack_sync(&input, &frame));
    check_frame("sync", &frame, BT_CAN_ID_SYNC, expected);
    (void)memset(&output, 0, sizeof(output));
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_sync(&frame, &output));
    CHECK_U(input.main_time_ms, output.main_time_ms);
    CHECK_U(input.sync_sequence, output.sync_sequence);
    CHECK_U(input.flags, output.flags);

    input.main_time_ms = UINT32_MAX;
    input.sync_sequence = UINT16_MAX;
    input.flags = 0u;
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_sync(&input, &frame));
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_sync(&frame, &output));
    CHECK_U(UINT32_MAX, output.main_time_ms);
    CHECK_U(UINT16_MAX, output.sync_sequence);

    input.flags = 0x08u;
    CHECK_RESULT(BT_CAN_E_RESERVED, bt_can_pack_sync(&input, &frame));
    input.flags = 0u;
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_sync(&input, &frame));
    frame.length = 7u;
    CHECK_RESULT(BT_CAN_E_LENGTH, bt_can_unpack_sync(&frame, &output));
    frame.length = BT_CAN_FRAME_LENGTH;
    frame.id = BT_CAN_ID_START;
    CHECK_RESULT(BT_CAN_E_ID, bt_can_unpack_sync(&frame, &output));
    frame.id = BT_CAN_ID_SYNC;
    frame.data[6] = 2u;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_unpack_sync(&frame, &output));
    frame.data[6] = BT_CAN_PROTOCOL_VERSION;
    frame.data[7] = 0x80u;
    CHECK_RESULT(BT_CAN_E_RESERVED, bt_can_unpack_sync(&frame, &output));

    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_sync(NULL, &frame));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_sync(&input, NULL));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_sync(NULL, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_sync(&frame, NULL));
}

static void test_start(void)
{
    const uint8_t expected[8] = { 0xEFu, 0xBEu, 0xADu, 0xDEu, 0x34u, 0x12u, 0x00u, 0x01u };
    bt_can_start_t input = { UINT32_C(0xDEADBEEF), UINT16_C(0x1234),
                             BT_CAN_PROFILE_BASELINE, BT_CAN_START_ALLOW_DEGRADED };
    bt_can_start_t output;
    bt_can_frame_t frame;

    CHECK_RESULT(BT_CAN_OK, bt_can_pack_start(&input, &frame));
    check_frame("start", &frame, BT_CAN_ID_START, expected);
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_start(&frame, &output));
    CHECK_U(input.session_id, output.session_id);
    CHECK_U(input.command_sequence, output.command_sequence);
    CHECK_U(input.profile, output.profile);
    CHECK_U(input.flags, output.flags);

    input.profile = 1u;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_pack_start(&input, &frame));
    input.profile = BT_CAN_PROFILE_BASELINE;
    input.flags = 0x02u;
    CHECK_RESULT(BT_CAN_E_RESERVED, bt_can_pack_start(&input, &frame));
    input.flags = 0u;
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_start(&input, &frame));
    frame.length = 9u;
    CHECK_RESULT(BT_CAN_E_LENGTH, bt_can_unpack_start(&frame, &output));
    frame.length = BT_CAN_FRAME_LENGTH;
    frame.id = BT_CAN_ID_STOP;
    CHECK_RESULT(BT_CAN_E_ID, bt_can_unpack_start(&frame, &output));
    frame.id = BT_CAN_ID_START;
    frame.data[6] = 1u;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_unpack_start(&frame, &output));
    frame.data[6] = BT_CAN_PROFILE_BASELINE;
    frame.data[7] = 0x80u;
    CHECK_RESULT(BT_CAN_E_RESERVED, bt_can_unpack_start(&frame, &output));

    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_start(NULL, &frame));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_start(&input, NULL));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_start(NULL, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_start(&frame, NULL));
}

static void test_stop(void)
{
    const uint8_t expected[8] = { 0x40u, 0x30u, 0x20u, 0x10u, 0xEFu, 0xBEu, 0x00u, 0x00u };
    bt_can_stop_t input = { UINT32_C(0x10203040), UINT16_C(0xBEEF),
                            BT_CAN_STOP_DRAIN_BEFORE_ACK };
    bt_can_stop_t output;
    bt_can_frame_t frame;

    CHECK_RESULT(BT_CAN_OK, bt_can_pack_stop(&input, &frame));
    check_frame("stop", &frame, BT_CAN_ID_STOP, expected);
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_stop(&frame, &output));
    CHECK_U(input.session_id, output.session_id);
    CHECK_U(input.command_sequence, output.command_sequence);
    CHECK_U(input.shutdown_policy, output.shutdown_policy);

    input.shutdown_policy = 1u;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_pack_stop(&input, &frame));
    input.shutdown_policy = BT_CAN_STOP_DRAIN_BEFORE_ACK;
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_stop(&input, &frame));
    frame.length = 0u;
    CHECK_RESULT(BT_CAN_E_LENGTH, bt_can_unpack_stop(&frame, &output));
    frame.length = BT_CAN_FRAME_LENGTH;
    frame.id = BT_CAN_ID_START;
    CHECK_RESULT(BT_CAN_E_ID, bt_can_unpack_stop(&frame, &output));
    frame.id = BT_CAN_ID_STOP;
    frame.data[6] = 1u;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_unpack_stop(&frame, &output));
    frame.data[6] = BT_CAN_STOP_DRAIN_BEFORE_ACK;
    frame.data[7] = 1u;
    CHECK_RESULT(BT_CAN_E_RESERVED, bt_can_unpack_stop(&frame, &output));

    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_stop(NULL, &frame));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_stop(&input, NULL));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_stop(NULL, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_stop(&frame, NULL));
}

static void test_status_request(void)
{
    const uint8_t expected[8] = { 0xFEu, 0xCAu, 0x03u, 0u, 0u, 0u, 0u, 0u };
    bt_can_status_request_t input = { UINT16_C(0xCAFE), BT_CAN_STATUS_RESPONSE_MASK };
    bt_can_status_request_t output;
    bt_can_frame_t frame;

    CHECK_RESULT(BT_CAN_OK, bt_can_pack_status_request(&input, &frame));
    check_frame("status request", &frame, BT_CAN_ID_STATUS_REQUEST, expected);
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_status_request(&frame, &output));
    CHECK_U(input.command_sequence, output.command_sequence);
    CHECK_U(input.response_mask, output.response_mask);

    input.response_mask = 0x04u;
    CHECK_RESULT(BT_CAN_E_RESERVED, bt_can_pack_status_request(&input, &frame));
    input.response_mask = 0u;
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_status_request(&input, &frame));
    frame.length = 1u;
    CHECK_RESULT(BT_CAN_E_LENGTH, bt_can_unpack_status_request(&frame, &output));
    frame.length = BT_CAN_FRAME_LENGTH;
    frame.id = BT_CAN_ID_SYNC;
    CHECK_RESULT(BT_CAN_E_ID, bt_can_unpack_status_request(&frame, &output));
    frame.id = BT_CAN_ID_STATUS_REQUEST;
    frame.data[2] = 0x80u;
    CHECK_RESULT(BT_CAN_E_RESERVED, bt_can_unpack_status_request(&frame, &output));
    frame.data[2] = 0u;
    frame.data[5] = 1u;
    CHECK_RESULT(BT_CAN_E_RESERVED, bt_can_unpack_status_request(&frame, &output));

    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_status_request(NULL, &frame));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_status_request(&input, NULL));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_status_request(NULL, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_status_request(&frame, NULL));
}

static void test_config(void)
{
    const uint8_t expected[8] = { 0x55u, 0x00u, 0x34u, 0x12u, 0x78u, 0x56u, 0x34u, 0x12u };
    bt_can_config_t input = { 0x55u, UINT16_C(0x1234), UINT32_C(0x12345678) };
    bt_can_config_t output;
    bt_can_frame_t frame;
    uint8_t hub_id = BT_CAN_NO_HUB;

    CHECK_RESULT(BT_CAN_OK, bt_can_pack_config(3u, &input, &frame));
    check_frame("config", &frame, (uint16_t)(BT_CAN_ID_CONFIG_BASE + 3u), expected);
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_config(&frame, &hub_id, &output));
    CHECK_U(3u, hub_id);
    CHECK_U(input.opcode, output.opcode);
    CHECK_U(input.command_sequence, output.command_sequence);
    CHECK_U(input.value, output.value);

    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_pack_config(BT_CAN_HUB_COUNT, &input, &frame));
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_config(0u, &input, &frame));
    frame.length = 7u;
    CHECK_RESULT(BT_CAN_E_LENGTH, bt_can_unpack_config(&frame, &hub_id, &output));
    frame.length = BT_CAN_FRAME_LENGTH;
    frame.id = BT_CAN_ID_HEARTBEAT_BASE;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_unpack_config(&frame, &hub_id, &output));
    frame.id = BT_CAN_ID_CONFIG_BASE;
    frame.data[1] = 1u;
    CHECK_RESULT(BT_CAN_E_RESERVED, bt_can_unpack_config(&frame, &hub_id, &output));

    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_config(0u, NULL, &frame));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_config(0u, &input, NULL));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_config(NULL, &hub_id, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_config(&frame, NULL, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_config(&frame, &hub_id, NULL));
}

static void test_heartbeat(void)
{
    const uint8_t expected[8] = { 0x02u, 0x07u, 0x01u, 0x05u, 0x24u, 0xAAu, 0xBBu, 0xFFu };
    bt_can_heartbeat_t input = { 2u, 7u, 0x05u, 0x24u, 0xAAu, 0xBBu,
                                 BT_CAN_HEARTBEAT_FLAGS_MASK };
    bt_can_heartbeat_t output;
    bt_can_frame_t frame;
    uint8_t hub_id = BT_CAN_NO_HUB;

    CHECK_RESULT(BT_CAN_OK, bt_can_pack_heartbeat(2u, &input, &frame));
    check_frame("heartbeat", &frame, (uint16_t)(BT_CAN_ID_HEARTBEAT_BASE + 2u), expected);
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_heartbeat(&frame, &hub_id, &output));
    CHECK_U(2u, hub_id);
    CHECK_U(input.firmware_major, output.firmware_major);
    CHECK_U(input.firmware_minor, output.firmware_minor);
    CHECK_U(input.online_mask, output.online_mask);
    CHECK_U(input.packed_accuracy, output.packed_accuracy);
    CHECK_U(input.uart_error_low, output.uart_error_low);
    CHECK_U(input.can_drop_low, output.can_drop_low);
    CHECK_U(input.flags, output.flags);

    input.online_mask = 0x08u;
    CHECK_RESULT(BT_CAN_E_RESERVED, bt_can_pack_heartbeat(0u, &input, &frame));
    input.online_mask = 0u;
    input.packed_accuracy = 0x40u;
    CHECK_RESULT(BT_CAN_E_RESERVED, bt_can_pack_heartbeat(0u, &input, &frame));
    input.packed_accuracy = 0u;
    input.flags = BT_CAN_HEARTBEAT_TIMING_DEGRADED;
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_heartbeat(0u, &input, &frame));
    CHECK_U(0x80u, frame.data[7]);
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_heartbeat(&frame, &hub_id, &output));
    CHECK_U(BT_CAN_HEARTBEAT_TIMING_DEGRADED, output.flags);
    input.flags = 0u;
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_pack_heartbeat(BT_CAN_HUB_COUNT, &input, &frame));
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_heartbeat(0u, &input, &frame));
    frame.length = 7u;
    CHECK_RESULT(BT_CAN_E_LENGTH, bt_can_unpack_heartbeat(&frame, &hub_id, &output));
    frame.length = BT_CAN_FRAME_LENGTH;
    frame.id = BT_CAN_ID_ANCHOR_BASE;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_unpack_heartbeat(&frame, &hub_id, &output));
    frame.id = BT_CAN_ID_HEARTBEAT_BASE;
    frame.data[2] = 2u;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_unpack_heartbeat(&frame, &hub_id, &output));
    frame.data[2] = BT_CAN_PROTOCOL_VERSION;
    frame.data[3] = 0x08u;
    CHECK_RESULT(BT_CAN_E_RESERVED, bt_can_unpack_heartbeat(&frame, &hub_id, &output));
    frame.data[3] = 0u;
    frame.data[4] = 0x80u;
    CHECK_RESULT(BT_CAN_E_RESERVED, bt_can_unpack_heartbeat(&frame, &hub_id, &output));
    frame.data[4] = 0u;
    frame.data[7] = BT_CAN_HEARTBEAT_TIMING_DEGRADED;
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_heartbeat(&frame, &hub_id, &output));
    CHECK_U(BT_CAN_HEARTBEAT_TIMING_DEGRADED, output.flags);

    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_heartbeat(0u, NULL, &frame));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_heartbeat(0u, &input, NULL));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_heartbeat(NULL, &hub_id, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_heartbeat(&frame, NULL, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_heartbeat(&frame, &hub_id, NULL));
}

static void test_anchor(void)
{
    const uint8_t expected[8] = { 0xB2u, 0xA1u, 0x78u, 0x56u, 0x34u, 0x12u, 0xEFu, 0xBEu };
    bt_can_anchor_t input = { UINT16_C(0xA1B2), UINT32_C(0x12345678), UINT16_C(0xBEEF) };
    bt_can_anchor_t output;
    bt_can_frame_t frame;
    uint8_t hub_id = BT_CAN_NO_HUB;

    CHECK_RESULT(BT_CAN_OK, bt_can_pack_anchor(3u, &input, &frame));
    check_frame("anchor", &frame, (uint16_t)(BT_CAN_ID_ANCHOR_BASE + 3u), expected);
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_anchor(&frame, &hub_id, &output));
    CHECK_U(3u, hub_id);
    CHECK_U(input.sample_counter, output.sample_counter);
    CHECK_U(input.local_time_us, output.local_time_us);
    CHECK_U(input.sync_sequence, output.sync_sequence);

    input.sample_counter = UINT16_MAX;
    input.local_time_us = UINT32_MAX;
    input.sync_sequence = UINT16_MAX;
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_anchor(0u, &input, &frame));
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_anchor(&frame, &hub_id, &output));
    CHECK_U(UINT16_MAX, output.sample_counter);
    CHECK_U(UINT32_MAX, output.local_time_us);
    CHECK_U(UINT16_MAX, output.sync_sequence);

    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_pack_anchor(BT_CAN_HUB_COUNT, &input, &frame));
    frame.length = 6u;
    CHECK_RESULT(BT_CAN_E_LENGTH, bt_can_unpack_anchor(&frame, &hub_id, &output));
    frame.length = BT_CAN_FRAME_LENGTH;
    frame.id = BT_CAN_ID_EVENT_BASE;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_unpack_anchor(&frame, &hub_id, &output));

    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_anchor(0u, NULL, &frame));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_anchor(0u, &input, NULL));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_anchor(NULL, &hub_id, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_anchor(&frame, NULL, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_anchor(&frame, &hub_id, NULL));
}

static void test_event(void)
{
    const uint8_t expected[8] = { 0x04u, 0x02u, 0xCDu, 0xABu, 0x20u, 0x10u, 0x02u, 0x07u };
    bt_can_event_t input = { BT_CAN_EVENT_UART_PARSER_THRESHOLD, 2u, UINT16_C(0xABCD),
                             UINT16_C(0x1020), BT_CAN_SEVERITY_ERROR,
                             BT_CAN_EVENT_FLAGS_MASK };
    bt_can_event_t output;
    bt_can_frame_t frame;
    uint8_t hub_id = BT_CAN_NO_HUB;

    CHECK_RESULT(BT_CAN_OK, bt_can_pack_event(1u, &input, &frame));
    check_frame("event", &frame, (uint16_t)(BT_CAN_ID_EVENT_BASE + 1u), expected);
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_event(&frame, &hub_id, &output));
    CHECK_U(1u, hub_id);
    CHECK_U(input.event_code, output.event_code);
    CHECK_U(input.port_id, output.port_id);
    CHECK_U(input.sample_counter, output.sample_counter);
    CHECK_U(input.value, output.value);
    CHECK_U(input.severity, output.severity);
    CHECK_U(input.flags, output.flags);

    input.port_id = BT_CAN_EVENT_HUB_PORT;
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_event(0u, &input, &frame));
    input.port_id = BT_CAN_PORT_COUNT;
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_pack_event(0u, &input, &frame));
    input.port_id = 0u;
    input.event_code = 0u;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_pack_event(0u, &input, &frame));
    input.event_code = (uint8_t)(BT_CAN_EVENT_HUB_BOOT_RESET_CAUSE + 1u);
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_pack_event(0u, &input, &frame));
    input.event_code = BT_CAN_EVENT_SENSOR_TIMEOUT;
    input.severity = 4u;
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_pack_event(0u, &input, &frame));
    input.severity = BT_CAN_SEVERITY_INFO;
    input.flags = 0x08u;
    CHECK_RESULT(BT_CAN_E_RESERVED, bt_can_pack_event(0u, &input, &frame));
    input.flags = 0u;
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_pack_event(BT_CAN_HUB_COUNT, &input, &frame));
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_event(0u, &input, &frame));
    frame.length = 7u;
    CHECK_RESULT(BT_CAN_E_LENGTH, bt_can_unpack_event(&frame, &hub_id, &output));
    frame.length = BT_CAN_FRAME_LENGTH;
    frame.id = BT_CAN_ID_ACK_BASE;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_unpack_event(&frame, &hub_id, &output));
    frame.id = BT_CAN_ID_EVENT_BASE;
    frame.data[0] = 0u;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_unpack_event(&frame, &hub_id, &output));
    frame.data[0] = BT_CAN_EVENT_SENSOR_TIMEOUT;
    frame.data[1] = 3u;
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_unpack_event(&frame, &hub_id, &output));
    frame.data[1] = 0u;
    frame.data[6] = 4u;
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_unpack_event(&frame, &hub_id, &output));
    frame.data[6] = BT_CAN_SEVERITY_INFO;
    frame.data[7] = 0x80u;
    CHECK_RESULT(BT_CAN_E_RESERVED, bt_can_unpack_event(&frame, &hub_id, &output));

    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_event(0u, NULL, &frame));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_event(0u, &input, NULL));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_event(NULL, &hub_id, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_event(&frame, NULL, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_event(&frame, &hub_id, NULL));
}

static void test_ack(void)
{
    const uint8_t expected[8] = { 0x21u, 0x04u, 0x57u, 0x13u, 0xEFu, 0xCDu, 0xABu, 0x89u };
    bt_can_ack_t input = { (uint8_t)BT_CAN_ID_START, BT_CAN_ACK_CONFLICT,
                           UINT16_C(0x1357), UINT32_C(0x89ABCDEF) };
    bt_can_ack_t output;
    bt_can_frame_t frame;
    uint8_t hub_id = BT_CAN_NO_HUB;

    CHECK_RESULT(BT_CAN_OK, bt_can_pack_ack(0u, &input, &frame));
    check_frame("ack", &frame, BT_CAN_ID_ACK_BASE, expected);
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_ack(&frame, &hub_id, &output));
    CHECK_U(0u, hub_id);
    CHECK_U(input.command_kind, output.command_kind);
    CHECK_U(input.result, output.result);
    CHECK_U(input.command_sequence, output.command_sequence);
    CHECK_U(input.context, output.context);

    input.command_kind = (uint8_t)BT_CAN_ID_STOP;
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_ack(0u, &input, &frame));
    input.command_kind = (uint8_t)BT_CAN_ID_STATUS_REQUEST;
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_ack(0u, &input, &frame));
    input.command_kind = (uint8_t)BT_CAN_ID_CONFIG_BASE;
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_ack(0u, &input, &frame));
    input.command_kind = 0u;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_pack_ack(0u, &input, &frame));
    input.command_kind = (uint8_t)BT_CAN_ID_START;
    input.result = (uint8_t)(BT_CAN_ACK_INTERNAL_ERROR + 1u);
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_pack_ack(0u, &input, &frame));
    input.result = BT_CAN_ACK_OK;
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_pack_ack(BT_CAN_HUB_COUNT, &input, &frame));
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_ack(0u, &input, &frame));
    frame.length = 7u;
    CHECK_RESULT(BT_CAN_E_LENGTH, bt_can_unpack_ack(&frame, &hub_id, &output));
    frame.length = BT_CAN_FRAME_LENGTH;
    frame.id = BT_CAN_ID_CONFIG_BASE;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_unpack_ack(&frame, &hub_id, &output));
    frame.id = BT_CAN_ID_ACK_BASE;
    frame.data[0] = 0x24u;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_unpack_ack(&frame, &hub_id, &output));
    frame.data[0] = (uint8_t)BT_CAN_ID_START;
    frame.data[1] = (uint8_t)(BT_CAN_ACK_INTERNAL_ERROR + 1u);
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_unpack_ack(&frame, &hub_id, &output));

    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_ack(0u, NULL, &frame));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_ack(0u, &input, NULL));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_ack(NULL, &hub_id, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_ack(&frame, NULL, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_ack(&frame, &hub_id, NULL));
}

static void test_vector(void)
{
    const uint8_t expected[8] = { 0xE8u, 0x03u, 0x06u, 0xFFu, 0x2Au, 0x00u, 0x01u, 0x02u };
    bt_can_vector_t input = { 1000, -250, 42, 513u };
    bt_can_vector_t output;
    bt_can_frame_t frame;
    bt_can_route_t route;

    CHECK_RESULT(BT_CAN_OK,
                 bt_can_pack_vector(2u, 1u, BT_CAN_SENSOR_GYROSCOPE, &input, &frame));
    check_frame("vector", &frame, 0x149u, expected);
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_vector(&frame, &route, &output));
    CHECK_U(BT_CAN_KIND_SENSOR, route.kind);
    CHECK_U(2u, route.hub_id);
    CHECK_U(1u, route.port_id);
    CHECK_U(BT_CAN_SENSOR_GYROSCOPE, route.sensor_type);
    CHECK_I(input.x, output.x);
    CHECK_I(input.y, output.y);
    CHECK_I(input.z, output.z);
    CHECK_U(input.sample_counter, output.sample_counter);

    input.x = INT16_MIN;
    input.y = INT16_MAX;
    input.z = -1;
    input.sample_counter = UINT16_MAX;
    CHECK_RESULT(BT_CAN_OK,
                 bt_can_pack_vector(0u, 0u, BT_CAN_SENSOR_ACCELEROMETER, &input, &frame));
    CHECK_U(0x00u, frame.data[0]);
    CHECK_U(0x80u, frame.data[1]);
    CHECK_U(0xFFu, frame.data[2]);
    CHECK_U(0x7Fu, frame.data[3]);
    CHECK_U(0xFFu, frame.data[4]);
    CHECK_U(0xFFu, frame.data[5]);
    CHECK_U(0xFFu, frame.data[6]);
    CHECK_U(0xFFu, frame.data[7]);
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_vector(&frame, &route, &output));
    CHECK_I(INT16_MIN, output.x);
    CHECK_I(INT16_MAX, output.y);
    CHECK_I(-1, output.z);
    CHECK_U(UINT16_MAX, output.sample_counter);

    CHECK_RESULT(BT_CAN_E_RANGE,
                 bt_can_pack_vector(BT_CAN_HUB_COUNT, 0u, 0u, &input, &frame));
    CHECK_RESULT(BT_CAN_E_RANGE,
                 bt_can_pack_vector(0u, BT_CAN_PORT_COUNT, 0u, &input, &frame));
    CHECK_RESULT(BT_CAN_E_TYPE,
                 bt_can_pack_vector(0u, 0u, BT_CAN_SENSOR_ROTATION_A, &input, &frame));
    CHECK_RESULT(BT_CAN_OK,
                 bt_can_pack_vector(0u, 0u, BT_CAN_SENSOR_MAGNETOMETER, &input, &frame));
    frame.length = 7u;
    CHECK_RESULT(BT_CAN_E_LENGTH, bt_can_unpack_vector(&frame, &route, &output));
    frame.length = BT_CAN_FRAME_LENGTH;
    frame.id = BT_CAN_ID_SYNC;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_unpack_vector(&frame, &route, &output));
    CHECK_RESULT(BT_CAN_OK,
                 bt_can_sensor_id(0u, 0u, BT_CAN_SENSOR_STATUS, &frame.id));
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_unpack_vector(&frame, &route, &output));

    CHECK_RESULT(BT_CAN_E_NULL,
                 bt_can_pack_vector(0u, 0u, 0u, NULL, &frame));
    CHECK_RESULT(BT_CAN_E_NULL,
                 bt_can_pack_vector(0u, 0u, 0u, &input, NULL));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_vector(NULL, &route, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_vector(&frame, NULL, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_vector(&frame, &route, NULL));
}

static void test_sensor_status(void)
{
    const uint8_t expected[8] = { 0xEFu, 0xBEu, 0x00u, 0x01u, 0x03u, 0xFFu, 0x12u, 0x34u };
    bt_can_sensor_status_t input = { UINT16_C(0xBEEF), 0u, 1u, 3u,
                                     BT_CAN_SENSOR_FLAGS_MASK, 0x12u, 0x34u };
    bt_can_sensor_status_t output;
    bt_can_frame_t frame;
    bt_can_route_t route;

    CHECK_RESULT(BT_CAN_OK, bt_can_pack_sensor_status(3u, 2u, &input, &frame));
    check_frame("sensor status", &frame, 0x175u, expected);
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_sensor_status(&frame, &route, &output));
    CHECK_U(BT_CAN_KIND_SENSOR, route.kind);
    CHECK_U(3u, route.hub_id);
    CHECK_U(2u, route.port_id);
    CHECK_U(BT_CAN_SENSOR_STATUS, route.sensor_type);
    CHECK_U(input.sample_counter, output.sample_counter);
    CHECK_U(input.accel_accuracy, output.accel_accuracy);
    CHECK_U(input.gyro_accuracy, output.gyro_accuracy);
    CHECK_U(input.mag_accuracy, output.mag_accuracy);
    CHECK_U(input.flags, output.flags);
    CHECK_U(input.reset_count_low, output.reset_count_low);
    CHECK_U(input.parser_error_low, output.parser_error_low);

    input.sample_counter = 0u;
    input.flags = 0u;
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_sensor_status(0u, 0u, &input, &frame));
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_sensor_status(&frame, &route, &output));
    CHECK_U(0u, output.sample_counter);

    input.accel_accuracy = 4u;
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_pack_sensor_status(0u, 0u, &input, &frame));
    input.accel_accuracy = 0u;
    input.gyro_accuracy = 4u;
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_pack_sensor_status(0u, 0u, &input, &frame));
    input.gyro_accuracy = 0u;
    input.mag_accuracy = 4u;
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_pack_sensor_status(0u, 0u, &input, &frame));
    input.mag_accuracy = 0u;
    input.flags = BT_CAN_SENSOR_TIMING_ESTIMATED;
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_sensor_status(0u, 0u, &input, &frame));
    CHECK_U(0x80u, frame.data[5]);
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_sensor_status(&frame, &route, &output));
    CHECK_U(BT_CAN_SENSOR_TIMING_ESTIMATED, output.flags);
    input.flags = 0u;
    CHECK_RESULT(BT_CAN_E_RANGE,
                 bt_can_pack_sensor_status(BT_CAN_HUB_COUNT, 0u, &input, &frame));
    CHECK_RESULT(BT_CAN_E_RANGE,
                 bt_can_pack_sensor_status(0u, BT_CAN_PORT_COUNT, &input, &frame));
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_sensor_status(0u, 0u, &input, &frame));
    frame.length = 7u;
    CHECK_RESULT(BT_CAN_E_LENGTH, bt_can_unpack_sensor_status(&frame, &route, &output));
    frame.length = BT_CAN_FRAME_LENGTH;
    frame.id = BT_CAN_ID_SYNC;
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_unpack_sensor_status(&frame, &route, &output));
    CHECK_RESULT(BT_CAN_OK,
                 bt_can_sensor_id(0u, 0u, BT_CAN_SENSOR_ACCELEROMETER, &frame.id));
    CHECK_RESULT(BT_CAN_E_TYPE, bt_can_unpack_sensor_status(&frame, &route, &output));
    CHECK_RESULT(BT_CAN_OK, bt_can_pack_sensor_status(0u, 0u, &input, &frame));
    frame.data[2] = 4u;
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_unpack_sensor_status(&frame, &route, &output));
    frame.data[2] = 0u;
    frame.data[3] = 4u;
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_unpack_sensor_status(&frame, &route, &output));
    frame.data[3] = 0u;
    frame.data[4] = 4u;
    CHECK_RESULT(BT_CAN_E_RANGE, bt_can_unpack_sensor_status(&frame, &route, &output));
    frame.data[4] = 0u;
    frame.data[5] = BT_CAN_SENSOR_TIMING_ESTIMATED;
    CHECK_RESULT(BT_CAN_OK, bt_can_unpack_sensor_status(&frame, &route, &output));
    CHECK_U(BT_CAN_SENSOR_TIMING_ESTIMATED, output.flags);

    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_sensor_status(0u, 0u, NULL, &frame));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_pack_sensor_status(0u, 0u, &input, NULL));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_sensor_status(NULL, &route, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_sensor_status(&frame, NULL, &output));
    CHECK_RESULT(BT_CAN_E_NULL, bt_can_unpack_sensor_status(&frame, &route, NULL));
}

static uint32_t g_random_state = UINT32_C(0x6D2B79F5);

static uint32_t deterministic_u32(void)
{
    uint32_t value = g_random_state;

    value ^= value << 13u;
    value ^= value >> 17u;
    value ^= value << 5u;
    g_random_state = value;
    return value;
}

static uint16_t deterministic_u16(void)
{
    return (uint16_t)(deterministic_u32() & UINT32_C(0xFFFF));
}

static uint8_t deterministic_u8(void)
{
    return (uint8_t)(deterministic_u32() & UINT32_C(0xFF));
}

static int16_t deterministic_i16(void)
{
    const int32_t shifted = (int32_t)(deterministic_u32() & UINT32_C(0xFFFF))
                            - INT32_C(32768);
    return (int16_t)shifted;
}

static void test_deterministic_round_trips(void)
{
    static const int16_t signed_edges[] = {
        INT16_MIN, INT16_MAX, -1, 0, 1, -32767, 32766
    };
    static const uint8_t ack_kinds[] = {
        0x21u, 0x22u, 0x23u, 0x30u
    };
    unsigned int iteration;

    for (iteration = 0u; iteration < 256u; ++iteration) {
        bt_can_frame_t frame = { 0u, 0u, { 0u } };
        uint8_t hub_id = (uint8_t)(deterministic_u8() & 0x03u);
        uint8_t decoded_hub = BT_CAN_NO_HUB;
        uint8_t port_id = (uint8_t)(deterministic_u8() % 3u);
        uint8_t accuracy0 = (uint8_t)(deterministic_u8() & 0x03u);
        uint8_t accuracy1 = (uint8_t)(deterministic_u8() & 0x03u);
        uint8_t accuracy2 = (uint8_t)(deterministic_u8() & 0x03u);
        uint8_t packed_accuracy = 0u;
        uint8_t unpacked0 = 0u;
        uint8_t unpacked1 = 0u;
        uint8_t unpacked2 = 0u;
        bt_can_sync_t sync_input = {
            deterministic_u32(), deterministic_u16(),
            (uint8_t)(deterministic_u8() & BT_CAN_SYNC_FLAGS_MASK)
        };
        bt_can_sync_t sync_output = { 0u, 0u, 0u };
        bt_can_start_t start_input = {
            deterministic_u32(), deterministic_u16(), BT_CAN_PROFILE_BASELINE,
            (uint8_t)(deterministic_u8() & BT_CAN_START_FLAGS_MASK)
        };
        bt_can_start_t start_output = { 0u, 0u, 0u, 0u };
        bt_can_stop_t stop_input = {
            deterministic_u32(), deterministic_u16(), BT_CAN_STOP_DRAIN_BEFORE_ACK
        };
        bt_can_stop_t stop_output = { 0u, 0u, 0u };
        bt_can_status_request_t request_input = {
            deterministic_u16(),
            (uint8_t)(deterministic_u8() & BT_CAN_STATUS_RESPONSE_MASK)
        };
        bt_can_status_request_t request_output = { 0u, 0u };
        bt_can_config_t config_input = {
            deterministic_u8(), deterministic_u16(), deterministic_u32()
        };
        bt_can_config_t config_output = { 0u, 0u, 0u };
        bt_can_heartbeat_t heartbeat_input = {
            deterministic_u8(), deterministic_u8(),
            (uint8_t)(deterministic_u8() & 0x07u), 0u,
            deterministic_u8(), deterministic_u8(), deterministic_u8()
        };
        bt_can_heartbeat_t heartbeat_output = { 0u, 0u, 0u, 0u, 0u, 0u, 0u };
        bt_can_anchor_t anchor_input = {
            deterministic_u16(), deterministic_u32(), deterministic_u16()
        };
        bt_can_anchor_t anchor_output = { 0u, 0u, 0u };
        bt_can_event_t event_input = {
            (uint8_t)(1u + (deterministic_u8() % 9u)),
            ((iteration & 3u) == 0u) ? BT_CAN_EVENT_HUB_PORT : port_id,
            deterministic_u16(), deterministic_u16(),
            (uint8_t)(deterministic_u8() & 0x03u),
            (uint8_t)(deterministic_u8() & BT_CAN_EVENT_FLAGS_MASK)
        };
        bt_can_event_t event_output = { 0u, 0u, 0u, 0u, 0u, 0u };
        bt_can_ack_t ack_input = {
            ack_kinds[iteration % (sizeof(ack_kinds) / sizeof(ack_kinds[0]))],
            (uint8_t)(deterministic_u8() % 6u),
            deterministic_u16(), deterministic_u32()
        };
        bt_can_ack_t ack_output = { 0u, 0u, 0u, 0u };
        bt_can_vector_t vector_input;
        bt_can_vector_t vector_output = { 0, 0, 0, 0u };
        bt_can_sensor_status_t status_input = {
            deterministic_u16(), accuracy0, accuracy1, accuracy2,
            deterministic_u8(), deterministic_u8(), deterministic_u8()
        };
        bt_can_sensor_status_t status_output = { 0u, 0u, 0u, 0u, 0u, 0u, 0u };
        bt_can_route_t route = { BT_CAN_KIND_INVALID, 0u, 0u, 0u };
        uint8_t sensor_type = (uint8_t)(iteration % 3u);

        CHECK_RESULT(BT_CAN_OK,
                     bt_can_pack_accuracy(accuracy0, accuracy1, accuracy2,
                                          &packed_accuracy));
        CHECK_RESULT(BT_CAN_OK,
                     bt_can_unpack_accuracy(packed_accuracy, &unpacked0,
                                            &unpacked1, &unpacked2));
        CHECK_U(accuracy0, unpacked0);
        CHECK_U(accuracy1, unpacked1);
        CHECK_U(accuracy2, unpacked2);

        CHECK_RESULT(BT_CAN_OK, bt_can_pack_sync(&sync_input, &frame));
        CHECK_RESULT(BT_CAN_OK, bt_can_unpack_sync(&frame, &sync_output));
        CHECK_U(sync_input.main_time_ms, sync_output.main_time_ms);
        CHECK_U(sync_input.sync_sequence, sync_output.sync_sequence);
        CHECK_U(sync_input.flags, sync_output.flags);

        CHECK_RESULT(BT_CAN_OK, bt_can_pack_start(&start_input, &frame));
        CHECK_RESULT(BT_CAN_OK, bt_can_unpack_start(&frame, &start_output));
        CHECK_U(start_input.session_id, start_output.session_id);
        CHECK_U(start_input.command_sequence, start_output.command_sequence);
        CHECK_U(start_input.profile, start_output.profile);
        CHECK_U(start_input.flags, start_output.flags);

        CHECK_RESULT(BT_CAN_OK, bt_can_pack_stop(&stop_input, &frame));
        CHECK_RESULT(BT_CAN_OK, bt_can_unpack_stop(&frame, &stop_output));
        CHECK_U(stop_input.session_id, stop_output.session_id);
        CHECK_U(stop_input.command_sequence, stop_output.command_sequence);
        CHECK_U(stop_input.shutdown_policy, stop_output.shutdown_policy);

        CHECK_RESULT(BT_CAN_OK,
                     bt_can_pack_status_request(&request_input, &frame));
        CHECK_RESULT(BT_CAN_OK,
                     bt_can_unpack_status_request(&frame, &request_output));
        CHECK_U(request_input.command_sequence, request_output.command_sequence);
        CHECK_U(request_input.response_mask, request_output.response_mask);

        CHECK_RESULT(BT_CAN_OK,
                     bt_can_pack_config(hub_id, &config_input, &frame));
        CHECK_RESULT(BT_CAN_OK,
                     bt_can_unpack_config(&frame, &decoded_hub, &config_output));
        CHECK_U(hub_id, decoded_hub);
        CHECK_U(config_input.opcode, config_output.opcode);
        CHECK_U(config_input.command_sequence, config_output.command_sequence);
        CHECK_U(config_input.value, config_output.value);

        heartbeat_input.packed_accuracy = packed_accuracy;
        if ((iteration & 1u) == 0u) {
            heartbeat_input.flags = (uint8_t)(heartbeat_input.flags |
                                               BT_CAN_HEARTBEAT_TIMING_DEGRADED);
        } else {
            heartbeat_input.flags = (uint8_t)(heartbeat_input.flags & 0x7Fu);
        }
        CHECK_RESULT(BT_CAN_OK,
                     bt_can_pack_heartbeat(hub_id, &heartbeat_input, &frame));
        CHECK_RESULT(BT_CAN_OK,
                     bt_can_unpack_heartbeat(&frame, &decoded_hub,
                                             &heartbeat_output));
        CHECK_U(hub_id, decoded_hub);
        CHECK_U(heartbeat_input.firmware_major, heartbeat_output.firmware_major);
        CHECK_U(heartbeat_input.firmware_minor, heartbeat_output.firmware_minor);
        CHECK_U(heartbeat_input.online_mask, heartbeat_output.online_mask);
        CHECK_U(heartbeat_input.packed_accuracy, heartbeat_output.packed_accuracy);
        CHECK_U(heartbeat_input.uart_error_low, heartbeat_output.uart_error_low);
        CHECK_U(heartbeat_input.can_drop_low, heartbeat_output.can_drop_low);
        CHECK_U(heartbeat_input.flags, heartbeat_output.flags);
        CHECK_U((iteration & 1u) == 0u,
                (heartbeat_output.flags & BT_CAN_HEARTBEAT_TIMING_DEGRADED) != 0u);

        CHECK_RESULT(BT_CAN_OK,
                     bt_can_pack_anchor(hub_id, &anchor_input, &frame));
        CHECK_RESULT(BT_CAN_OK,
                     bt_can_unpack_anchor(&frame, &decoded_hub, &anchor_output));
        CHECK_U(hub_id, decoded_hub);
        CHECK_U(anchor_input.sample_counter, anchor_output.sample_counter);
        CHECK_U(anchor_input.local_time_us, anchor_output.local_time_us);
        CHECK_U(anchor_input.sync_sequence, anchor_output.sync_sequence);

        CHECK_RESULT(BT_CAN_OK,
                     bt_can_pack_event(hub_id, &event_input, &frame));
        CHECK_RESULT(BT_CAN_OK,
                     bt_can_unpack_event(&frame, &decoded_hub, &event_output));
        CHECK_U(hub_id, decoded_hub);
        CHECK_U(event_input.event_code, event_output.event_code);
        CHECK_U(event_input.port_id, event_output.port_id);
        CHECK_U(event_input.sample_counter, event_output.sample_counter);
        CHECK_U(event_input.value, event_output.value);
        CHECK_U(event_input.severity, event_output.severity);
        CHECK_U(event_input.flags, event_output.flags);

        CHECK_RESULT(BT_CAN_OK, bt_can_pack_ack(hub_id, &ack_input, &frame));
        CHECK_RESULT(BT_CAN_OK,
                     bt_can_unpack_ack(&frame, &decoded_hub, &ack_output));
        CHECK_U(hub_id, decoded_hub);
        CHECK_U(ack_input.command_kind, ack_output.command_kind);
        CHECK_U(ack_input.result, ack_output.result);
        CHECK_U(ack_input.command_sequence, ack_output.command_sequence);
        CHECK_U(ack_input.context, ack_output.context);

        if (iteration < sizeof(signed_edges) / sizeof(signed_edges[0])) {
            vector_input.x = signed_edges[iteration];
            vector_input.y = signed_edges[(iteration + 2u) %
                                          (sizeof(signed_edges) / sizeof(signed_edges[0]))];
            vector_input.z = signed_edges[(iteration + 4u) %
                                          (sizeof(signed_edges) / sizeof(signed_edges[0]))];
        } else {
            vector_input.x = deterministic_i16();
            vector_input.y = deterministic_i16();
            vector_input.z = deterministic_i16();
        }
        vector_input.sample_counter = deterministic_u16();
        CHECK_RESULT(BT_CAN_OK,
                     bt_can_pack_vector(hub_id, port_id, sensor_type,
                                        &vector_input, &frame));
        CHECK_RESULT(BT_CAN_OK,
                     bt_can_unpack_vector(&frame, &route, &vector_output));
        CHECK_U(BT_CAN_KIND_SENSOR, route.kind);
        CHECK_U(hub_id, route.hub_id);
        CHECK_U(port_id, route.port_id);
        CHECK_U(sensor_type, route.sensor_type);
        CHECK_I(vector_input.x, vector_output.x);
        CHECK_I(vector_input.y, vector_output.y);
        CHECK_I(vector_input.z, vector_output.z);
        CHECK_U(vector_input.sample_counter, vector_output.sample_counter);

        if ((iteration & 1u) == 0u) {
            status_input.flags = (uint8_t)(status_input.flags |
                                            BT_CAN_SENSOR_TIMING_ESTIMATED);
        } else {
            status_input.flags = (uint8_t)(status_input.flags & 0x7Fu);
        }
        CHECK_RESULT(BT_CAN_OK,
                     bt_can_pack_sensor_status(hub_id, port_id,
                                               &status_input, &frame));
        CHECK_RESULT(BT_CAN_OK,
                     bt_can_unpack_sensor_status(&frame, &route,
                                                 &status_output));
        CHECK_U(BT_CAN_KIND_SENSOR, route.kind);
        CHECK_U(hub_id, route.hub_id);
        CHECK_U(port_id, route.port_id);
        CHECK_U(BT_CAN_SENSOR_STATUS, route.sensor_type);
        CHECK_U(status_input.sample_counter, status_output.sample_counter);
        CHECK_U(status_input.accel_accuracy, status_output.accel_accuracy);
        CHECK_U(status_input.gyro_accuracy, status_output.gyro_accuracy);
        CHECK_U(status_input.mag_accuracy, status_output.mag_accuracy);
        CHECK_U(status_input.flags, status_output.flags);
        CHECK_U(status_input.reset_count_low, status_output.reset_count_low);
        CHECK_U(status_input.parser_error_low, status_output.parser_error_low);
        CHECK_U((iteration & 1u) == 0u,
                (status_output.flags & BT_CAN_SENSOR_TIMING_ESTIMATED) != 0u);
    }
}

int main(void)
{
    test_id_helpers();
    test_exhaustive_id_routing();
    test_literal_identifier_boundaries();
    test_accuracy();
    test_sync();
    test_start();
    test_stop();
    test_status_request();
    test_config();
    test_heartbeat();
    test_anchor();
    test_event();
    test_ack();
    test_vector();
    test_sensor_status();
    test_deterministic_round_trips();

    if (g_failures != 0u) {
        (void)fprintf(stderr, "%lu of %lu protocol checks failed\n", g_failures, g_checks);
        return 1;
    }

    (void)printf("All %lu BreathTrack protocol checks passed.\n", g_checks);
    return 0;
}
