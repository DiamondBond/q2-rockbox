/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * The Shanling Q2's Bluetooth headset or car is told what Rockbox plays.
 *
 * A car's display asks over AVRCP what is playing, and the Q2's bluetoothd
 * answers from the media players registered with its org.bluez.Media1
 * (RegisterPlayer): the registration holds the track, the play state and the
 * position, and a PropertiesChanged on the player's path updates them. Stock
 * registers none; Q2 Pod's q2mpris registers one for its own player and stops
 * before Rockbox starts. A registration lasts as long as the connection that
 * made it, which a dbus-send (one call, then exit) can't give, so this is
 * libdbus: the Q2's own libdbus-1.so.3, its calls declared below, as q2-pod's
 * q2mpris declares them, since the sysroot has no libdbus headers. The player
 * advertises no controls (CanControl, CanPlay, ...), so media.c never calls
 * it and the headset's keys keep their present path through uinput.
 *
 * It all runs on shanlingq2_codec's status thread, each of its passes (four a
 * second while Bluetooth is the output), so no Rockbox thread waits on the
 * bus: a registration or a send blocks that thread at most as its dbus-sends
 * do. The track comes from apps (PLAYBACK_EVENT_TRACK_CHANGE), copied here
 * under a lock; a pass sends what changed since the last. When the DAC takes
 * over the bus connection is closed, and bluetoothd drops the player with it,
 * as it does when Rockbox exits.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "audio.h"
#include "kernel.h"
#include "shanlingq2_player.h"

/* libdbus 1.12's, as the Q2's rootfs has it: what this file uses, with the
 * structs a caller allocates laid out as libdbus's own on 32 bits */
typedef unsigned dbus_bool_t;
typedef int dbus_int32_t;
typedef long long dbus_int64_t;
typedef struct DBusConnection DBusConnection;
typedef struct DBusMessage DBusMessage;
typedef struct {
    void *dummy1, *dummy2;
    unsigned dummy3;
    int dummy4[9];
    void *pad2, *pad3;
} DBusMessageIter;
typedef struct {
    const char *name, *message;
    unsigned dummy;
    void *padding1;
} DBusError;
typedef enum { DBUS_BUS_SESSION, DBUS_BUS_SYSTEM } DBusBusType;
typedef enum { DBUS_HANDLER_RESULT_HANDLED, DBUS_HANDLER_RESULT_NOT_YET_HANDLED } DBusHandlerResult;
typedef enum { DBUS_DISPATCH_DATA_REMAINS } DBusDispatchStatus;
typedef DBusHandlerResult (*DBusHandleMessageFunction)(DBusConnection *, DBusMessage *, void *);
#define DBUS_TYPE_INVALID     0
#define DBUS_TYPE_ARRAY       'a'
#define DBUS_TYPE_DICT_ENTRY  'e'
#define DBUS_TYPE_OBJECT_PATH 'o'
#define DBUS_TYPE_STRING      's'
#define DBUS_TYPE_VARIANT     'v'
#define DBUS_MESSAGE_TYPE_METHOD_RETURN 2
#define DBUS_SERVICE_DBUS          "org.freedesktop.DBus"
#define DBUS_INTERFACE_DBUS        "org.freedesktop.DBus"
#define DBUS_INTERFACE_PROPERTIES  "org.freedesktop.DBus.Properties"
DBusConnection *dbus_bus_get_private(DBusBusType, DBusError *);
void dbus_bus_add_match(DBusConnection *, const char *, DBusError *);
dbus_bool_t dbus_connection_add_filter(DBusConnection *, DBusHandleMessageFunction, void *,
                                       void (*)(void *));
void dbus_connection_set_exit_on_disconnect(DBusConnection *, dbus_bool_t);
void dbus_connection_set_change_sigpipe(dbus_bool_t);
dbus_bool_t dbus_connection_read_write_dispatch(DBusConnection *, int);
DBusDispatchStatus dbus_connection_get_dispatch_status(DBusConnection *);
dbus_bool_t dbus_connection_send(DBusConnection *, DBusMessage *, unsigned *);
DBusMessage *dbus_connection_send_with_reply_and_block(DBusConnection *, DBusMessage *, int,
                                                       DBusError *);
dbus_bool_t dbus_connection_get_is_connected(DBusConnection *);
void dbus_connection_close(DBusConnection *), dbus_connection_unref(DBusConnection *);
void dbus_error_init(DBusError *), dbus_error_free(DBusError *);
dbus_bool_t dbus_error_has_name(const DBusError *, const char *);
dbus_bool_t dbus_validate_utf8(const char *, DBusError *);
DBusMessage *dbus_message_new_method_call(const char *, const char *, const char *, const char *);
DBusMessage *dbus_message_new_signal(const char *, const char *, const char *);
void dbus_message_unref(DBusMessage *);
int dbus_message_get_type(DBusMessage *);
unsigned dbus_message_get_serial(DBusMessage *), dbus_message_get_reply_serial(DBusMessage *);
dbus_bool_t dbus_message_is_signal(DBusMessage *, const char *, const char *);
dbus_bool_t dbus_message_is_method_call(DBusMessage *, const char *, const char *);
void dbus_message_set_auto_start(DBusMessage *, dbus_bool_t);
void dbus_message_iter_init_append(DBusMessage *, DBusMessageIter *);
dbus_bool_t dbus_message_iter_open_container(DBusMessageIter *, int, const char *,
                                             DBusMessageIter *);
dbus_bool_t dbus_message_iter_close_container(DBusMessageIter *, DBusMessageIter *);
dbus_bool_t dbus_message_iter_append_basic(DBusMessageIter *, int, const void *);

#define PLAYER_PATH  "/rockbox/player"
#define TRACK_PATH   "/rockbox/track"
#define PLAYER_IFACE "org.mpris.MediaPlayer2.Player"
#define BLUEZ        "org.bluez"
#define ADAPTER      "/org/bluez/hci0"
#define MEDIA_IFACE  "org.bluez.Media1"
#define FIELD_MAX    256
#define SEEK_US      3000000 /* a position this far from the one expected is a seek */

/* The track, from apps on the main thread; read on the status thread */
struct track {
    char title[FIELD_MAX], artist[FIELD_MAX], album[FIELD_MAX];
    unsigned long length_ms;
    int tracknum;
    unsigned gen; /* counts the tracks handed over */
};
static pthread_mutex_t pl_mtx = PTHREAD_MUTEX_INITIALIZER;
static struct track pl_track;
static const unsigned long *pl_elapsed;

/* A tag into a field: cut on a UTF-8 character boundary (a continuation byte
 * is 10xxxxxx), then checked once as libdbus checks a string it sends (it
 * aborts on one it wouldn't): a bad one goes out empty */
static void field(char *out, const char *value)
{
    if (!value)
        value = "";
    size_t n = strlen(value);
    if (n > FIELD_MAX - 1) {
        n = FIELD_MAX - 1;
        while (n && ((unsigned char)value[n] & 0xc0) == 0x80)
            n--;
    }
    memcpy(out, value, n);
    out[n] = '\0';
    if (!dbus_validate_utf8(out, NULL))
        out[0] = '\0';
}

void shanlingq2_player_track(const char *title, const char *artist, const char *album,
                             unsigned long length_ms, int tracknum,
                             const unsigned long *elapsed)
{
    pthread_mutex_lock(&pl_mtx);
    field(pl_track.title, title);
    field(pl_track.artist, artist);
    field(pl_track.album, album);
    pl_track.length_ms = length_ms;
    pl_track.tracknum = tracknum;
    pl_track.gen++;
    pl_elapsed = elapsed;
    pthread_mutex_unlock(&pl_mtx);
}

/* ---- the status thread ---- */

/* What is sent: a snapshot taken on the thread */
struct snap {
    struct track t;
    const char *status; /* Playing, Paused, Stopped */
    bool playing, stopped;
    int64_t position_us;
};

static void take_snap(struct snap *s)
{
    const unsigned long *elapsed;
    pthread_mutex_lock(&pl_mtx);
    s->t = pl_track;
    elapsed = pl_elapsed;
    pthread_mutex_unlock(&pl_mtx);
    int a = audio_status(); /* as bt_status_check reads it, on this thread */
    s->stopped = !(a & AUDIO_STATUS_PLAY);
    s->playing = !s->stopped && !(a & AUDIO_STATUS_PAUSE);
    s->status = s->stopped ? "Stopped" : s->playing ? "Playing" : "Paused";
    s->position_us = !s->stopped && elapsed ? (int64_t)*elapsed * 1000 : 0;
}

/* a{sv} entries. A libdbus call that fails (out of memory) leaves the message
 * unfit to send: ok says so, and the message is dropped unsent */
static bool ok;

static void entry_open(DBusMessageIter *dict, const char *key, const char *sig,
                       DBusMessageIter *entry, DBusMessageIter *variant)
{
    ok = ok && dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, NULL, entry) &&
         dbus_message_iter_append_basic(entry, DBUS_TYPE_STRING, &key) &&
         dbus_message_iter_open_container(entry, DBUS_TYPE_VARIANT, sig, variant);
}

static void entry_close(DBusMessageIter *dict, DBusMessageIter *entry, DBusMessageIter *variant)
{
    ok = ok && dbus_message_iter_close_container(entry, variant) &&
         dbus_message_iter_close_container(dict, entry);
}

/* one value of a basic type: sig is its signature, value points at it (at the
 * char * for a string) */
static void put_basic(DBusMessageIter *dict, const char *key, const char *sig, const void *value)
{
    DBusMessageIter entry, variant;
    entry_open(dict, key, sig, &entry, &variant);
    ok = ok && dbus_message_iter_append_basic(&variant, sig[0], value);
    entry_close(dict, &entry, &variant);
}

static void put_string(DBusMessageIter *dict, const char *key, const char *value)
{
    put_basic(dict, key, "s", &value);
}

/* Metadata: a{sv} with the xesam/mpris keys media.c reads */
static void put_metadata(DBusMessageIter *dict, const struct track *t)
{
    DBusMessageIter entry, variant, inner, aentry, avariant, array;
    const char *id = TRACK_PATH, *artist = t->artist;
    dbus_int64_t length_us = (dbus_int64_t)t->length_ms * 1000;
    dbus_int32_t tracknum = t->tracknum;
    entry_open(dict, "Metadata", "a{sv}", &entry, &variant);
    ok = ok && dbus_message_iter_open_container(&variant, DBUS_TYPE_ARRAY, "{sv}", &inner);
    put_basic(&inner, "mpris:trackid", "o", &id);
    put_string(&inner, "xesam:title", t->title);
    entry_open(&inner, "xesam:artist", "as", &aentry, &avariant);
    ok = ok && dbus_message_iter_open_container(&avariant, DBUS_TYPE_ARRAY, "s", &array) &&
         dbus_message_iter_append_basic(&array, DBUS_TYPE_STRING, &artist) &&
         dbus_message_iter_close_container(&avariant, &array);
    entry_close(&inner, &aentry, &avariant);
    put_string(&inner, "xesam:album", t->album);
    put_basic(&inner, "mpris:length", "x", &length_us);
    put_basic(&inner, "xesam:trackNumber", "i", &tracknum);
    ok = ok && dbus_message_iter_close_container(&variant, &inner);
    entry_close(dict, &entry, &variant);
}

/* The properties media.c reads, in its order: Metadata resets its position,
 * so it comes first. Each is an AVRCP notification to the headset: the track
 * only when it changed, the position only when it jumped (media.c counts it
 * on by itself, and tells the headset "seek" for every Position) */
static void put_properties(DBusMessageIter *dict, const struct snap *s, bool track, bool position)
{
    dbus_int64_t position_us = s->position_us;
    put_string(dict, "Identity", "Rockbox");
    if (track)
        put_metadata(dict, &s->t);
    put_string(dict, "PlaybackStatus", s->status);
    if (position)
        put_basic(dict, "Position", "x", &position_us);
}

static DBusConnection *conn;
static bool registered;
static bool refused; /* bluetoothd said no: again on its signals, or a new output */
static unsigned late_serial; /* RegisterPlayer still outstanding after the timeout */
static struct snap sent; /* what the headset has */
static long sent_at;     /* when, for the position it counts on from there */

/* 1 registered with s; 2 it was already (an earlier call's reply came too
 * late, and bluetoothd holds that call's snapshot, not s); 0 refused: no
 * bluetoothd, no adapter yet, or no answer in time */
static int register_player(const struct snap *s)
{
    late_serial = 0;
    DBusMessage *m = dbus_message_new_method_call(BLUEZ, ADAPTER, MEDIA_IFACE, "RegisterPlayer");
    if (!m)
        return 0;
    DBusMessageIter args, dict;
    const char *path = PLAYER_PATH;
    dbus_message_set_auto_start(m, 0); /* no bluetoothd: no starting one */
    dbus_message_iter_init_append(m, &args);
    ok = dbus_message_iter_append_basic(&args, DBUS_TYPE_OBJECT_PATH, &path) &&
         dbus_message_iter_open_container(&args, DBUS_TYPE_ARRAY, "{sv}", &dict);
    put_properties(&dict, s, true, true);
    ok = ok && dbus_message_iter_close_container(&args, &dict);
    if (!ok) {
        dbus_message_unref(m);
        return 0;
    }
    DBusError err;
    dbus_error_init(&err);
    DBusMessage *reply = dbus_connection_send_with_reply_and_block(conn, m, 2000, &err);
    if (!reply && dbus_error_has_name(&err, "org.freedesktop.DBus.Error.NoReply"))
        late_serial = dbus_message_get_serial(m);
    dbus_message_unref(m);
    if (reply) {
        dbus_message_unref(reply);
        return 1;
    }
    int r = dbus_error_has_name(&err, "org.bluez.Error.AlreadyExists") ? 2 : 0;
    dbus_error_free(&err);
    return r;
}

/* PropertiesChanged(interface, changed a{sv}, invalidated as); true if sent */
static bool send_changed(const struct snap *s, bool track, bool position)
{
    DBusMessage *sig = dbus_message_new_signal(PLAYER_PATH, DBUS_INTERFACE_PROPERTIES,
                                               "PropertiesChanged");
    if (!sig)
        return false;
    DBusMessageIter args, dict, invalidated;
    const char *iface = PLAYER_IFACE;
    dbus_message_iter_init_append(sig, &args);
    ok = dbus_message_iter_append_basic(&args, DBUS_TYPE_STRING, &iface) &&
         dbus_message_iter_open_container(&args, DBUS_TYPE_ARRAY, "{sv}", &dict);
    put_properties(&dict, s, track, position);
    ok = ok && dbus_message_iter_close_container(&args, &dict) &&
         dbus_message_iter_open_container(&args, DBUS_TYPE_ARRAY, "s", &invalidated) &&
         dbus_message_iter_close_container(&args, &invalidated) &&
         dbus_connection_send(conn, sig, NULL);
    dbus_message_unref(sig);
    return ok;
}

/* bluetoothd comes and goes with stock's Bluetooth off and on: whatever was
 * registered went with it, and its adapter object comes a moment after its
 * name (InterfacesAdded). It lets a player go with Release when it drops the
 * adapter. The next pass registers again. */
static DBusHandlerResult on_message(DBusConnection *c, DBusMessage *m, void *user)
{
    (void)c;
    (void)user;
    if (dbus_message_is_signal(m, DBUS_INTERFACE_DBUS, "NameOwnerChanged") ||
        dbus_message_is_method_call(m, PLAYER_IFACE, "Release")) {
        registered = false;
        refused = false;
        late_serial = 0;
    } else if (late_serial && dbus_message_get_type(m) == DBUS_MESSAGE_TYPE_METHOD_RETURN &&
               dbus_message_get_reply_serial(m) == late_serial) {
        /* A late success installed the snapshot sent with that call. The
         * normal comparison below catches up any changes made meanwhile. */
        late_serial = 0;
        registered = true;
        refused = false;
    } else if (dbus_message_is_signal(m, "org.freedesktop.DBus.ObjectManager", "InterfacesAdded"))
        refused = false;
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

static void bus_close(void)
{
    dbus_connection_close(conn);
    dbus_connection_unref(conn);
    conn = NULL;
    registered = false;
    late_serial = 0;
    /* a refusal was this connection's: the next sees no signal to clear it */
    refused = false;
}

static bool bus_open(void)
{
    dbus_connection_set_change_sigpipe(0); /* Rockbox's SIGPIPE stays as it is */
    conn = dbus_bus_get_private(DBUS_BUS_SYSTEM, NULL);
    if (!conn)
        return false;
    dbus_connection_set_exit_on_disconnect(conn, 0);
    if (!dbus_connection_add_filter(conn, on_message, NULL, NULL)) {
        bus_close();
        return false;
    }
    /* matches a failed add leave unmatched: a bluetoothd restart then shows
     * only as a Release, or the next output choice */
    dbus_bus_add_match(conn, "type='signal',sender='" DBUS_SERVICE_DBUS "',interface='"
                       DBUS_INTERFACE_DBUS "',member='NameOwnerChanged',arg0='" BLUEZ "'", NULL);
    dbus_bus_add_match(conn, "type='signal',sender='" BLUEZ "',interface="
                       "'org.freedesktop.DBus.ObjectManager',member='InterfacesAdded'", NULL);
    return true;
}

void shanlingq2_player_pass(bool bt)
{
    if (!bt) {
        /* bluetoothd drops every player a connection registered when it
         * closes; nothing would read the bus meanwhile, and a Bluetooth
         * output opens it again */
        if (conn)
            bus_close();
        return;
    }
    if (!conn && !bus_open())
        return; /* ponytail: no system bus: tried again each pass */
    /* the bus: bluetoothd's coming and going (on_message) */
    while (dbus_connection_read_write_dispatch(conn, 0) &&
           dbus_connection_get_dispatch_status(conn) == DBUS_DISPATCH_DATA_REMAINS)
        ;
    if (!dbus_connection_get_is_connected(conn)) {
        bus_close();
        return;
    }
    struct snap s;
    take_snap(&s);
    long now = current_tick;
    if (!registered) {
        if (refused)
            return;
        int r = register_player(&s);
        registered = r != 0;
        refused = !registered;
        sent = s;
        sent_at = now;
        if (r == 2)
            sent.t.gen--; /* it holds the earlier call's: refresh next pass */
        return;
    }
    bool track = s.t.gen != sent.t.gen;
    int64_t expect = track ? 0 :
        sent.position_us + (sent.playing ? (int64_t)(now - sent_at) * (1000000 / HZ) : 0);
    bool position = !s.stopped && llabs(s.position_us - expect) >= SEEK_US;
    if (!track && !position && s.status == sent.status)
        return;
    if (!send_changed(&s, track, position))
        return; /* the next pass sends it */
    sent = s;
    sent_at = now;
}
