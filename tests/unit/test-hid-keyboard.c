/*
 * QEMU HID keyboard tests
 *
 * This work is licensed under the terms of the GNU GPL, version 2 or later.
 * See the COPYING file in the top-level directory.
 */

#include "qemu/osdep.h"
#include "hw/input/hid.h"
#include "ui/console.h"

/* Stand-ins for the input core: key numbers are one-byte set 1 scancodes. */
static const QemuInputHandler *keyboard_handler;

int qemu_input_key_value_to_scancode(const KeyValue *value, bool down,
                                     int *codes)
{
    g_assert_cmpint(value->type, ==, KEY_VALUE_KIND_NUMBER);
    codes[0] = value->u.number.data | (down ? 0 : 0x80);
    return 1;
}

QemuInputHandlerState *qemu_input_handler_register(
    DeviceState *dev, const QemuInputHandler *handler)
{
    keyboard_handler = handler;
    return NULL;
}

void qemu_input_handler_activate(QemuInputHandlerState *s)
{
}

void qemu_input_handler_unregister(QemuInputHandlerState *s)
{
    g_assert_not_reached();
}

void kbd_put_ledstate(int ledstate)
{
    g_assert_not_reached();
}

static void queue_keycodes(HIDState *hs, const uint32_t *keycodes,
                           size_t count)
{
    size_t i;

    g_assert_cmpuint(hs->n + count, <=, QUEUE_LENGTH);
    for (i = 0; i < count; i++) {
        hs->kbd.keycodes[(hs->head + hs->n) & QUEUE_MASK] = keycodes[i];
        hs->n++;
    }
}

/*
 * An extended key (E0-prefixed) queues two scancodes; the prefix alone
 * does not change the report.  One poll must still deliver the key.
 */
static void test_extended_key_report(void)
{
    static const uint32_t press[] = { 0xe0, 0x50 };
    static const uint32_t release[] = { 0xe0, 0xd0 };
    HIDState hs = {
        .kind = HID_KEYBOARD,
    };
    uint8_t report[8];

    queue_keycodes(&hs, press, G_N_ELEMENTS(press));
    g_assert_cmpint(hid_keyboard_poll(&hs, report, sizeof(report)), ==, 8);
    g_assert_cmpuint(hs.n, ==, 0);
    g_assert_cmpuint(report[0], ==, 0);
    g_assert_cmpuint(report[2], ==, 0x51);   /* HID usage: DownArrow */

    queue_keycodes(&hs, release, G_N_ELEMENTS(release));
    g_assert_cmpint(hid_keyboard_poll(&hs, report, sizeof(report)), ==, 8);
    g_assert_cmpuint(hs.n, ==, 0);
    g_assert_cmpuint(report[0], ==, 0);
    g_assert_cmpuint(report[2], ==, 0);
}

/*
 * Two queued presses produce two distinct reports; the coalescing loop
 * must not merge them into one.
 */
static void test_distinct_reports_remain_queued(void)
{
    static const uint32_t presses[] = { 0x1e, 0x30 };  /* 'a', 'b' */
    HIDState hs = {
        .kind = HID_KEYBOARD,
    };
    uint8_t report[8];

    queue_keycodes(&hs, presses, G_N_ELEMENTS(presses));
    g_assert_cmpint(hid_keyboard_poll(&hs, report, sizeof(report)), ==, 8);
    g_assert_cmpuint(hs.n, ==, 1);
    g_assert_cmpuint(report[2], ==, 0x04);   /* HID usage: 'a' */
    g_assert_cmpuint(report[3], ==, 0);

    g_assert_cmpint(hid_keyboard_poll(&hs, report, sizeof(report)), ==, 8);
    g_assert_cmpuint(hs.n, ==, 0);
    g_assert_cmpuint(report[2], ==, 0x04);
    g_assert_cmpuint(report[3], ==, 0x05);   /* HID usage: 'b' */
}

static void ignore_event(HIDState *hs)
{
}

static void send_key(HIDState *hs, int scancode, bool down)
{
    KeyValue value = {
        .type = KEY_VALUE_KIND_NUMBER,
        .u.number.data = scancode,
    };
    InputKeyEvent key = {
        .key = &value,
        .down = down,
    };
    InputEvent evt = {
        .type = INPUT_EVENT_KIND_KEY,
        .u.key.data = &key,
    };

    keyboard_handler->event((DeviceState *)hs, NULL, &evt);
}

/* A burst longer than the queue arrives complete and in order. */
static void test_burst_is_kept(void)
{
    g_autofree HIDState *hs = g_new0(HIDState, 1);
    uint8_t report[8];
    int i;

    hid_init(hs, HID_KEYBOARD, ignore_event);
    for (i = 0; i < 3 * QUEUE_LENGTH; i++) {
        send_key(hs, 0x02 + i % 9, true);       /* '1' to '9' */
        send_key(hs, 0x02 + i % 9, false);
    }
    for (i = 0; i < 3 * QUEUE_LENGTH; i++) {
        hid_keyboard_poll(hs, report, sizeof(report));
        g_assert_cmpuint(report[2], ==, 0x1e + i % 9);
        g_assert_cmpuint(report[3], ==, 0);
        hid_keyboard_poll(hs, report, sizeof(report));
        g_assert_cmpuint(report[2], ==, 0);
    }
    g_assert_false(hid_has_events(hs));
}

/* When presses no longer fit, the releases of the held keys still do. */
static void test_overflow_keeps_releases(void)
{
    g_autofree HIDState *hs = g_new0(HIDState, 1);
    uint8_t report[8];
    int i;

    hid_init(hs, HID_KEYBOARD, ignore_event);
    send_key(hs, 0x2a, true);                   /* left Shift */
    for (i = 0; i < 2 * HID_KBD_PENDING; i++) {
        send_key(hs, 0x1e, true);               /* 'a', auto-repeated */
    }
    send_key(hs, 0x1e, false);
    send_key(hs, 0x2a, false);

    hid_keyboard_poll(hs, report, sizeof(report));
    g_assert_cmpuint(report[0], ==, 0x02);
    while (hid_has_events(hs)) {
        hid_keyboard_poll(hs, report, sizeof(report));
    }
    g_assert_cmpuint(report[0], ==, 0);
    g_assert_cmpuint(report[2], ==, 0);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/hid/keyboard/extended-key-report",
                    test_extended_key_report);
    g_test_add_func("/hid/keyboard/distinct-reports-remain-queued",
                    test_distinct_reports_remain_queued);
    g_test_add_func("/hid/keyboard/burst-is-kept", test_burst_is_kept);
    g_test_add_func("/hid/keyboard/overflow-keeps-releases",
                    test_overflow_keeps_releases);
    return g_test_run();
}
