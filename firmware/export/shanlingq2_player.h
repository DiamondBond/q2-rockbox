/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * The Shanling Q2's Bluetooth headset or car is told what Rockbox plays
 * (target/hosted/shanling/shanlingq2_player.c)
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
#ifndef SHANLINGQ2_PLAYER_H
#define SHANLINGQ2_PLAYER_H

#include <stdbool.h>

/* apps (PLAYBACK_EVENT_TRACK_CHANGE): the track playing now. elapsed points
 * at the main thread's count for it (the playing mp3entry's, which stays
 * put), read later as one word. */
void shanlingq2_player_track(const char *title, const char *artist, const char *album,
                             unsigned long length_ms, int tracknum,
                             const unsigned long *elapsed);
/* shanlingq2_codec's status thread, each pass: bt says whether Bluetooth is
 * the output */
void shanlingq2_player_pass(bool bt);

#endif
