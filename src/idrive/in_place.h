/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 * in_place.h: a small text in /fs/ram3 that changes all the time while driving (the plugin's nbt-aa-gps and
 * nbt-aa-vehicle), written over itself. A new file and a rename each time also gave /fs/ram3 a new time stamp, and
 * nbt_knob reads the whole directory again at each (flagsNew), 50 times a second for a whole drive.
 *   - Only the first text, or the next one after somebody removed the file, is a new file and a rename, as before.
 *   - Then one write from the start, which the RAM disk takes as one message: a reader has the old text or the new one
 *     (the plugin's nbt-aa-trip relies on that too). Never cut first, never shorter than the file: empty lines at the
 *     end, which every reader skips, so nothing old stays behind the text.
 *   - Opened by its name each time, not kept open as nbt-aa-trip is: the close settles the file's own time (the Android
 *     Auto session takes no position older than 30 s by it), and a removed file is seen.
 * Plain C that compiles as C++ too. Host test: test_vehicle_feed_host.cpp.
 */
#ifndef NBT_IN_PLACE_H
#define NBT_IN_PLACE_H

#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

/* the first n of b's size bytes are the text, the empty lines go behind it; 0 = not written */
static inline int in_place(const char* path, char* b, size_t n, size_t size)
{
    char fresh[80];
    struct stat st;
    int ok, fd = open(path, O_WRONLY);
    if (fd >= 0) {
        if (fstat(fd, &st) == 0)
            while (n < size && (off_t)n < st.st_size)
                b[n++] = '\n';
        ok = pwrite(fd, b, n, 0) == (ssize_t)n;
        close(fd);
        return ok;
    }
    snprintf(fresh, sizeof(fresh), "%s.new", path);
    if ((fd = open(fresh, O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0)
        return 0;
    ok = write(fd, b, n) == (ssize_t)n;
    close(fd);
    return ok && rename(fresh, path) == 0;
}

#endif
