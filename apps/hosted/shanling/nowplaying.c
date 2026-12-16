/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Shanling Q2: the current track for the Bluetooth headset or car
 * (firmware/target/hosted/shanling/shanlingq2_player.c sends it)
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
#include "config.h"
#include "appevents.h"
#include "audio.h"
#include "metadata.h"
#include "misc.h"
#include "pathfuncs.h"
#include "shanlingq2_player.h"
#include "nowplaying.h"

static void track_changed(unsigned short id, void *param)
{
    (void)id;
    struct mp3entry *id3 = ((struct track_event *)param)->id3;
    if (!id3)
        return;
    char buf[MAX_PATH];
    const char *title = id3->title;
    if ((!title || !*title) && *id3->path) { /* the file's name, as the WPS shows */
        path_basename(id3->path, &title);
        title = strip_extension(buf, sizeof buf, title);
    }
    /* id3 is the playing entry (static storage); its elapsed is kept by the
     * position callback, so the player reads it there, one word, no lock */
    shanlingq2_player_track(title, id3->artist, id3->album, id3->length, id3->tracknum,
                            &id3->elapsed);
}

void nowplaying_init(void)
{
    add_event(PLAYBACK_EVENT_TRACK_CHANGE, track_changed);
}
