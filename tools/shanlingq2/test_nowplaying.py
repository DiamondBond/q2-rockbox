#!/usr/bin/env python3
"""Host check: python3 tools/shanlingq2/test_nowplaying.py (requires cc).

The real shanlingq2_player.c against a stand-in libdbus that records what is
built and sent: the pass registers the player with bluetoothd once Bluetooth
is the output, Metadata before Position, sends only what changed (the state,
the track, a position that jumped), cuts and checks the tags, waits for
bluetoothd's own signals after a refusal, and closes the bus connection on
the DAC."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
codec = (root / "firmware/target/hosted/shanling/shanlingq2_codec.c").read_text()
# the codec's status thread makes the passes, after its own two looks
assert "        dev_volume_pass();\n        shanlingq2_player_pass(bt_output);" in codec

with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    (tmp / "config.h").write_text("")
    (tmp / "kernel.h").write_text("""
#define HZ 100
extern volatile long current_tick;
""")
    (tmp / "audio.h").write_text("""
#define AUDIO_STATUS_PLAY  1
#define AUDIO_STATUS_PAUSE 2
int audio_status(void);
""")
    (tmp / "test.c").write_text(r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "firmware/target/hosted/shanling/shanlingq2_player.c"
#define DBUS_TYPE_INT64 'x'

volatile long current_tick;
static int status;
int audio_status(void) { return status; }

/* ---- the stand-in libdbus: one message built at a time, sent ones logged ---- */
struct msg {
    char member[32];
    int is_signal;
    int type;
    unsigned serial, reply_serial;
    char keys[40][24];
    int nkeys;
    char status[16], title[FIELD_MAX];
    long long position;
    int has_position;
};
static struct msg cur, sent_log[64];
static int nsent;
static int register_result = 1; /* 1 registered, 0 refused, 2 AlreadyExists */
static int registers, bus_opens, bus_closes, connected = 1, bus_ok = 1;
static DBusHandleMessageFunction filter;
static int dummy;

static int has(const struct msg *m, const char *key)
{
    for (int i = 0; i < m->nkeys; i++)
        if (!strcmp(m->keys[i], key))
            return i + 1;
    return 0;
}
static struct msg *last(void) { assert(nsent > 0); return &sent_log[nsent - 1]; }

DBusConnection *dbus_bus_get_private(DBusBusType t, DBusError *e)
{
    (void)t; (void)e;
    if (!bus_ok) return NULL;
    bus_opens++;
    connected = 1;
    return (DBusConnection *)&dummy;
}
void dbus_bus_add_match(DBusConnection *c, const char *r, DBusError *e) { (void)c; (void)r; (void)e; }
dbus_bool_t dbus_connection_add_filter(DBusConnection *c, DBusHandleMessageFunction f, void *u, void (*fr)(void *))
{ (void)c; (void)u; (void)fr; filter = f; return 1; }
void dbus_connection_set_exit_on_disconnect(DBusConnection *c, dbus_bool_t b) { (void)c; (void)b; }
void dbus_connection_set_change_sigpipe(dbus_bool_t b) { (void)b; }
dbus_bool_t dbus_connection_read_write_dispatch(DBusConnection *c, int ms) { (void)c; (void)ms; return connected; }
DBusDispatchStatus dbus_connection_get_dispatch_status(DBusConnection *c) { (void)c; return (DBusDispatchStatus)1; }
dbus_bool_t dbus_connection_get_is_connected(DBusConnection *c) { (void)c; return connected; }
void dbus_connection_close(DBusConnection *c) { (void)c; bus_closes++; }
void dbus_connection_unref(DBusConnection *c) { (void)c; }
void dbus_error_init(DBusError *e) { e->name = NULL; }
void dbus_error_free(DBusError *e) { e->name = NULL; }
dbus_bool_t dbus_error_has_name(const DBusError *e, const char *n) { return e->name && !strcmp(e->name, n); }
dbus_bool_t dbus_validate_utf8(const char *s, DBusError *e) { (void)e; return strchr(s, '\xff') == NULL; }
DBusMessage *dbus_message_new_method_call(const char *d, const char *p, const char *i, const char *m)
{ (void)d; (void)p; (void)i; memset(&cur, 0, sizeof cur); snprintf(cur.member, sizeof cur.member, "%s", m); return (DBusMessage *)&cur; }
DBusMessage *dbus_message_new_signal(const char *p, const char *i, const char *m)
{ (void)p; (void)i; memset(&cur, 0, sizeof cur); cur.is_signal = 1; snprintf(cur.member, sizeof cur.member, "%s", m); return (DBusMessage *)&cur; }
void dbus_message_unref(DBusMessage *m) { (void)m; }
int dbus_message_get_type(DBusMessage *m) { return ((struct msg *)m)->type; }
unsigned dbus_message_get_serial(DBusMessage *m) { return ((struct msg *)m)->serial; }
unsigned dbus_message_get_reply_serial(DBusMessage *m) { return ((struct msg *)m)->reply_serial; }
dbus_bool_t dbus_message_is_signal(DBusMessage *m, const char *i, const char *mem)
{ (void)i; struct msg *x = (struct msg *)m; return x->is_signal && !strcmp(x->member, mem); }
dbus_bool_t dbus_message_is_method_call(DBusMessage *m, const char *i, const char *mem)
{ (void)i; struct msg *x = (struct msg *)m; return !x->is_signal && !strcmp(x->member, mem); }
void dbus_message_set_auto_start(DBusMessage *m, dbus_bool_t b) { (void)m; (void)b; }
void dbus_message_iter_init_append(DBusMessage *m, DBusMessageIter *it) { (void)m; memset(it, 0, sizeof *it); }
dbus_bool_t dbus_message_iter_open_container(DBusMessageIter *p, int type, const char *sig, DBusMessageIter *sub)
{ (void)p; (void)sig; memset(sub, 0, sizeof *sub); sub->dummy3 = type; return 1; }
dbus_bool_t dbus_message_iter_close_container(DBusMessageIter *p, DBusMessageIter *sub) { (void)p; (void)sub; return 1; }
dbus_bool_t dbus_message_iter_append_basic(DBusMessageIter *it, int type, const void *v)
{
    if (it->dummy3 == DBUS_TYPE_DICT_ENTRY && it->dummy4[0]++ == 0) {
        assert(type == DBUS_TYPE_STRING && cur.nkeys < 40);
        snprintf(cur.keys[cur.nkeys++], 24, "%s", *(const char *const *)v);
        return 1;
    }
    if (it->dummy3 == DBUS_TYPE_VARIANT && cur.nkeys) {
        const char *key = cur.keys[cur.nkeys - 1];
        if (type == DBUS_TYPE_STRING && !strcmp(key, "PlaybackStatus"))
            snprintf(cur.status, sizeof cur.status, "%s", *(const char *const *)v);
        if (type == DBUS_TYPE_STRING && !strcmp(key, "xesam:title"))
            snprintf(cur.title, sizeof cur.title, "%s", *(const char *const *)v);
        if (type == DBUS_TYPE_INT64 && !strcmp(key, "Position")) {
            cur.position = *(const dbus_int64_t *)v;
            cur.has_position = 1;
        }
    }
    return 1;
}
dbus_bool_t dbus_connection_send(DBusConnection *c, DBusMessage *m, unsigned *s)
{
    (void)c; (void)s;
    sent_log[nsent++] = *(struct msg *)m;
    return 1;
}
DBusMessage *dbus_connection_send_with_reply_and_block(DBusConnection *c, DBusMessage *m, int ms, DBusError *e)
{
    (void)c; (void)ms;
    assert(!strcmp(((struct msg *)m)->member, "RegisterPlayer"));
    ((struct msg *)m)->serial = ++registers;
    sent_log[nsent++] = *(struct msg *)m;
    if (register_result == 1)
        return m;
    e->name = register_result == 2 ? "org.bluez.Error.AlreadyExists" : "org.freedesktop.DBus.Error.NoReply";
    return NULL;
}

/* bluetoothd's side of the bus */
static void incoming(const char *member, int is_signal)
{
    struct msg in = { .is_signal = is_signal };
    snprintf(in.member, sizeof in.member, "%s", member);
    assert(filter);
    filter((DBusConnection *)&dummy, (DBusMessage *)&in, NULL);
}

int main(void)
{
    unsigned long elapsed = 0;
    struct msg *m;

    /* 1. the DAC output: nothing touches the bus */
    shanlingq2_player_pass(false);
    assert(bus_opens == 0 && nsent == 0);

    /* 2. Bluetooth: one registration, with every property, Metadata before
     * PlaybackStatus before Position, the track's keys inside it */
    shanlingq2_player_pass(true);
    assert(bus_opens == 1 && registers == 1 && nsent == 1);
    m = last();
    assert(has(m, "Identity") == 1);
    assert(has(m, "Metadata") && has(m, "PlaybackStatus") && has(m, "Position"));
    assert(has(m, "Metadata") < has(m, "PlaybackStatus") && has(m, "PlaybackStatus") < has(m, "Position"));
    assert(has(m, "mpris:trackid") && has(m, "xesam:title") && has(m, "xesam:artist") &&
           has(m, "xesam:album") && has(m, "mpris:length") && has(m, "xesam:trackNumber"));
    assert(!strcmp(m->status, "Stopped"));

    /* 3. nothing changed: nothing sent */
    shanlingq2_player_pass(true);
    shanlingq2_player_pass(true);
    assert(nsent == 1);

    /* 4. play: the state alone */
    status = AUDIO_STATUS_PLAY;
    shanlingq2_player_pass(true);
    assert(nsent == 2);
    m = last();
    assert(m->is_signal && !strcmp(m->member, "PropertiesChanged"));
    assert(!strcmp(m->status, "Playing") && !has(m, "Metadata") && !has(m, "Position"));

    /* 5. a track from apps: Metadata, no Position (it starts at 0) */
    shanlingq2_player_track("Song", "Artist", "Album", 200000, 3, &elapsed);
    shanlingq2_player_pass(true);
    assert(nsent == 3);
    m = last();
    assert(has(m, "Metadata") && !strcmp(m->title, "Song") && !has(m, "Position"));

    /* 6. the position counts on as bluetoothd expects: nothing; a jump: Position */
    current_tick += 100;
    elapsed = 1000;
    shanlingq2_player_pass(true);
    assert(nsent == 3);
    current_tick += 100;
    elapsed = 16000;
    shanlingq2_player_pass(true);
    assert(nsent == 4);
    m = last();
    assert(has(m, "Position") && m->position == 16000000LL && !has(m, "Metadata"));
    current_tick += 50;
    elapsed = 16500;
    shanlingq2_player_pass(true);
    assert(nsent == 4);

    /* 7. a track taken up part-way: Metadata and Position together */
    elapsed = 180000;
    shanlingq2_player_track("Resumed", "Artist", "Album", 400000, 4, &elapsed);
    shanlingq2_player_pass(true);
    assert(nsent == 5);
    m = last();
    assert(has(m, "Metadata") && has(m, "Position") && has(m, "Metadata") < has(m, "Position"));
    assert(m->position == 180000000LL);

    /* 8. pause, stop: the state; a stop sends no Position */
    status = AUDIO_STATUS_PLAY | AUDIO_STATUS_PAUSE;
    shanlingq2_player_pass(true);
    assert(nsent == 6 && !strcmp(last()->status, "Paused"));
    status = 0;
    elapsed = 0;
    shanlingq2_player_pass(true);
    assert(nsent == 7 && !strcmp(last()->status, "Stopped") && !has(last(), "Position"));

    /* 9. a tag libdbus would refuse goes out empty; a long one is cut between
     * characters; no title is an empty one */
    status = AUDIO_STATUS_PLAY;
    shanlingq2_player_track("bad\xff" "tag", "A", "B", 1000, 1, &elapsed);
    shanlingq2_player_pass(true);
    assert(nsent == 8 && !strcmp(last()->title, ""));
    char longtitle[400];
    for (int i = 0; i < 398; i += 2) { longtitle[i] = '\xc3'; longtitle[i + 1] = '\xa9'; }
    longtitle[398] = '\0';
    shanlingq2_player_track(longtitle, "A", "B", 1000, 1, &elapsed);
    shanlingq2_player_pass(true);
    assert(nsent == 9 && strlen(last()->title) == 254 && (unsigned char)last()->title[253] == 0xa9);
    shanlingq2_player_track(NULL, NULL, NULL, 0, 0, NULL);
    shanlingq2_player_pass(true);
    assert(nsent == 10 && !strcmp(last()->title, ""));

    /* 10. bluetoothd restarted: registered again on the next pass */
    incoming("NameOwnerChanged", 1);
    shanlingq2_player_pass(true);
    assert(registers == 2);

    /* 11. refused: one try, then only bluetoothd's own signals bring another */
    register_result = 0;
    incoming("Release", 0);
    shanlingq2_player_pass(true);
    assert(registers == 3);
    shanlingq2_player_pass(true);
    shanlingq2_player_pass(true);
    assert(registers == 3);
    incoming("InterfacesAdded", 1);
    shanlingq2_player_pass(true);
    assert(registers == 4);
    /* a reply that came too late: the path exists, but it holds that call's
     * snapshot, so the track that changed meanwhile goes at the next pass */
    shanlingq2_player_track("Later", "A", "B", 1000, 2, &elapsed);
    register_result = 2;
    incoming("InterfacesAdded", 1);
    int before = nsent;
    shanlingq2_player_pass(true);
    assert(registers == 5 && nsent == before + 1); /* the RegisterPlayer alone */
    shanlingq2_player_pass(true);
    assert(nsent == before + 2);
    m = last();
    assert(m->is_signal && has(m, "Metadata") && !strcmp(m->title, "Later"));
    before = nsent;
    shanlingq2_player_pass(true);
    assert(nsent == before);
    status = AUDIO_STATUS_PLAY | AUDIO_STATUS_PAUSE;
    shanlingq2_player_pass(true);
    assert(nsent == before + 1 && !strcmp(last()->status, "Paused"));
    register_result = 1;

    /* 12. the DAC takes over: the connection is closed once (bluetoothd drops
     * the player with it); Bluetooth again: opened and registered again */
    shanlingq2_player_pass(false);
    assert(bus_closes == 1);
    shanlingq2_player_pass(false);
    assert(bus_closes == 1);
    shanlingq2_player_pass(true);
    assert(bus_opens == 2 && registers == 6);

    /* 13. the bus went away: closed, then opened and registered again */
    connected = 0;
    shanlingq2_player_pass(true);
    assert(bus_closes == 2);
    shanlingq2_player_pass(true);
    assert(bus_opens == 3 && registers == 7);

    /* 13b. refused, then the bus went away: the new connection tries again */
    register_result = 0;
    incoming("Release", 0);
    shanlingq2_player_pass(true);
    assert(registers == 8);
    connected = 0;
    shanlingq2_player_pass(true);
    assert(bus_closes == 3);
    register_result = 1;
    shanlingq2_player_pass(true);
    assert(bus_opens == 4 && registers == 9);

    /* 13c. a register with no answer in time, then the DAC: bluetoothd may
     * hold that late registration, so the connection is closed all the same */
    register_result = 0;
    incoming("Release", 0);
    shanlingq2_player_pass(true);
    assert(registers == 10);
    shanlingq2_player_pass(false);
    assert(bus_closes == 4);
    register_result = 1;
    shanlingq2_player_pass(true);
    assert(bus_opens == 5 && registers == 11);

    /* 14. no system bus at all: nothing, and no crash */
    connected = 0;
    shanlingq2_player_pass(true);
    bus_ok = 0;
    shanlingq2_player_pass(true);
    shanlingq2_player_pass(true);
    assert(bus_closes == 5 && bus_opens == 5 && registers == 11);

    /* 15. A late success needs no new registration or adapter signal.
     * Another call's reply must not enable updates. */
    bus_ok = 1;
    register_result = 0;
    shanlingq2_player_pass(true);
    before = nsent;
    unsigned serial = last()->serial;
    shanlingq2_player_track("After timeout", "A", "B", 10000, 3, &elapsed);
    struct msg reply = { .type = DBUS_MESSAGE_TYPE_METHOD_RETURN, .reply_serial = serial - 1 };
    filter((DBusConnection *)&dummy, (DBusMessage *)&reply, NULL);
    shanlingq2_player_pass(true);
    assert(nsent == before);
    reply.reply_serial = serial;
    filter((DBusConnection *)&dummy, (DBusMessage *)&reply, NULL);
    shanlingq2_player_pass(true);
    assert(nsent == before + 1 && last()->is_signal && !strcmp(last()->title, "After timeout"));
    shanlingq2_player_pass(true);
    assert(nsent == before + 1);

    puts("test_nowplaying: ok");
    return 0;
}
''')
    subprocess.run(["cc", "-D_GNU_SOURCE", "-Wall", "-Wextra", "-Werror", "-fsanitize=undefined",
                    "-pthread", f"-I{tmp}", f"-I{root}",
                    f"-I{root / 'firmware/export'}", "-o", str(tmp / "test"), str(tmp / "test.c")],
                   check=True)
    subprocess.run([str(tmp / "test")], check=True, timeout=30)
