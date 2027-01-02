/* Host test of nbt_status.h: the lines and numbers our programs leave for Developer Options > Status and nbt_perf.
 * SPDX-License-Identifier: GPL-3.0-only
 *   D=$(mktemp -d); gcc -Wall -Wextra -DNBT_STATUS_DIR="\"$D/status\"" src/android_auto/test_nbt_status_host.c -o $D/t && $D/t; rm -rf $D
 *   as C++ too: g++ -x c++ -std=c++98 -Wno-variadic-macros ... */
#include "nbt_status.h"
#include <stdlib.h>
#include <sys/wait.h>

static int g_n, g_fail;
static void check(const char* what, int ok)
{
    ++g_n;
    if (!ok) {
        ++g_fail;
        printf("FAIL %s\n", what);
    }
}

static const char* file(const char* name)
{
    static char text[400];
    char path[200];
    int fd;
    ssize_t n;
    snprintf(path, sizeof(path), "%s/%s", NBT_STATUS_DIR, name);
    fd = open(path, O_RDONLY);
    n = fd >= 0 ? read(fd, text, sizeof(text) - 1) : -1;
    if (fd >= 0)
        close(fd);
    text[n > 0 ? n : 0] = 0;
    return text;
}
static long long inode(const char* name)
{
    char path[200];
    struct stat st;
    snprintf(path, sizeof(path), "%s/%s", NBT_STATUS_DIR, name);
    return stat(path, &st) ? 0 : (long long)st.st_ino;
}
static int parse(const char* line, const char* want)
{
    char text[NBT_STATUS_TEXT];
    long pid;
    long long since;
    if (!nbt_status_parse(line, &pid, &since, text))
        return want == 0;
    return want && !strcmp(text, want);
}

int main(void)
{
    struct nbt_status s = {"wifi", ""}, other = {"wifi", ""};
    char text[NBT_STATUS_TEXT], line[300], path[200];
    long pid = 0;
    long long since = -1, first, now = nbt_status_ms() / 1000;
    int i, status = 0;
    pid_t child;

    /* the line */
    errno = EDOM;
    nbt_status_set(&s, "%s, encrypts by itself", "RTL8812BU");
    check("the folder is made", inode("wifi") != 0);
    check("errno as before", errno == EDOM);
    check("no temporary file left", inode("wifi.tmp") == 0);
    check("read back", nbt_status_parse(file("wifi"), &pid, &since, text) && pid == (long)getpid() && since >= now && since <= now + 2 &&
                           !strcmp(text, "RTL8812BU, encrypts by itself"));
    check("alive: this program", nbt_status_alive(pid));
    first = inode("wifi");
    check("a second name for it", link(NBT_STATUS_DIR "/wifi", NBT_STATUS_DIR "/kept") == 0);   /* so that its inode is not used again at once */
    nbt_status_set(&s, "%s, encrypts by itself", "RTL8812BU");
    check("the same text: not written again", inode("wifi") == first);
    nbt_status_set(&s, "RTL8812BU, no phone connected");
    check("another text: written", inode("wifi") != first && strstr(file("wifi"), "no phone connected\n") != 0);
    first = inode("wifi");
    nbt_status_set(&s, "%s", "");
    check("no text: nothing changes", inode("wifi") == first);
    nbt_status_set(&s, "a\nb\tc\x7f\x80");
    check("one line whatever is in the text", parse(file("wifi"), "a?b?c??"));
    memset(line, 'x', sizeof(line));
    line[sizeof(line) - 1] = 0;
    nbt_status_set(&s, "%s", line);
    line[NBT_STATUS_TEXT - 1] = 0;
    check("too long: cut at 63 characters", parse(file("wifi"), line));
    nbt_status_clear(&other);
    check("clear without a text of its own: the file stays", inode("wifi") != 0);
    nbt_status_clear(&s);
    check("clean end: gone", inode("wifi") == 0 && !s.text[0]);
    nbt_status_set(&s, "again");
    check("and again", parse(file("wifi"), "again"));
    nbt_status_remove("wifi");
    check("removed by its name", inode("wifi") == 0);

    /* damaged lines */
    check("parse: whole", parse("123 45 Android Auto, cable\n", "Android Auto, cable"));
    check("parse: none", parse("", 0));
    check("parse: cut off in the text", parse("123 45 Android Au", 0));
    check("parse: cut off in the pid", parse("12", 0));
    check("parse: cut off before the text", parse("123 45 ", 0) && parse("123 45 \n", 0) && parse("123 45", 0) && parse("123 ", 0));
    check("parse: no pid", parse("Android Auto, cable\n", 0) && parse(" 1 2 x\n", 0) && parse("-5 2 x\n", 0));
    check("parse: pids kill() takes for more than one process", parse("0 2 x\n", 0) && parse("1 2 x\n", 0));
    check("parse: a pid too large", parse("99999999999 2 x\n", 0) && parse("4294967295 2 x\n", 0));
    check("parse: more than a line", parse("12 45 x\ny\n", 0) && parse("12 45 x\n\n", 0));
    check("parse: control and other characters", parse("12 45 a\tb\n", 0) && parse("12 45 \xc3\xa4\n", 0));
    memset(line, 'x', sizeof(line));
    memcpy(line, "12 45 ", 6);
    strcpy(line + 6 + NBT_STATUS_TEXT - 1, "\n");
    check("parse: the longest text", nbt_status_parse(line, &pid, &since, text) == 1 && strlen(text) == NBT_STATUS_TEXT - 1);
    memset(line + 6, 'x', 100);
    strcpy(line + 6 + NBT_STATUS_TEXT, "\n");
    check("parse: a text too long", nbt_status_parse(line, &pid, &since, text) == 0);
    for (i = 0; i < 200; ++i) {   /* every length of a whole line, and zeros */
        char part[64];
        snprintf(part, sizeof(part), "%.*s", i % 30, "1234 567 CarPlay, Wi-Fi\n");
        nbt_status_parse(part, &pid, &since, text);
    }

    /* a killed program */
    child = fork();
    if (!child) {
        struct nbt_status c = {"picture", ""};
        nbt_status_set(&c, "1280x720, up to 60/s, hardware decoder");
        _exit(0);
    }
    waitpid(child, &status, 0);
    check("killed: its line is there, its program is not", nbt_status_parse(file("picture"), &pid, &since, text) && pid == (long)child &&
                                                                !nbt_status_alive(pid));
    check("alive: never asked for a group or for everybody", !nbt_status_alive(0) && !nbt_status_alive(-1) && !nbt_status_alive(1));

    /* the numbers */
    nbt_status_num("sound", "dry=%d", 5);
    check("numbers: not while nothing measures", inode("sound.num") == 0);
    nbt_status_put("measuring", "\n");
    errno = EDOM;
    nbt_status_num("sound", "dry=%d cut=%d", 5, 6);
    snprintf(line, sizeof(line), "pid=%ld at=", (long)getpid());
    check("numbers: written while it does", !strncmp(file("sound.num"), line, strlen(line)) && strstr(file("sound.num"), " dry=5 cut=6\n") != 0 &&
                                                 errno == EDOM);
    memset(line, '9', sizeof(line));
    line[sizeof(line) - 1] = 0;
    nbt_status_num("sound", "dry=%s", line);
    check("numbers: too long: still a line", strlen(file("sound.num")) <= 199 && file("sound.num")[strlen(file("sound.num")) - 1] == '\n');

    /* the first picture since the start */
    nbt_status_first_picture();
    first = atoll(file("first-picture"));
    check("the first picture", first >= now && first <= now + 5);
    nbt_status_put("first-picture", "7\n");
    nbt_status_first_picture();
    check("only the first one", atoll(file("first-picture")) == 7);

    /* no folder and none to be had: the program goes on, the line comes once it can */
    snprintf(path, sizeof(path), "%s.away", NBT_STATUS_DIR);
    rename(NBT_STATUS_DIR, path);
    i = open(NBT_STATUS_DIR, O_WRONLY | O_CREAT, 0644);   /* a file where the folder was */
    if (i >= 0)
        close(i);
    memset(&s.text, 0, sizeof(s.text));
    nbt_status_set(&s, "nobody hears it");
    check("not written: not taken as written", !s.text[0]);
    nbt_status_num("wifi", "lost=1");
    nbt_status_first_picture();
    nbt_status_remove("wifi");
    unlink(NBT_STATUS_DIR);
    nbt_status_set(&s, "nobody hears it");
    check("the folder can be made again: written", parse(file("wifi"), "nobody hears it"));

    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
