/*
 * scene-fg: low-level foreground package relay for SceneNS.
 *
 * Uses the raw binder driver to call
 *   IActivityTaskManager.getTopVisibleActivity()  (transaction 0x56)
 * and
 *   IPowerManager.isInteractive()                  (transaction 0x11)
 * instead of spawning a shell and running dumpsys.
 *
 * Outputs live under Scene's private files directory (and a small status
 * file under the Relay app's private files directory); nothing is written
 * to /data/local/tmp.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <time.h>
#include <unistd.h>
#include <linux/android/binder.h>

#define PROCESS_NAME "kcompactd0"
#define SCENE_PKG "com.omarea.vtools"
#define DEFAULT_FILES_DIR "/data/user/0/com.omarea.vtools/files"
#define DEFAULT_DATA_DIR "/data/adb/systemrw"
#define DEFAULT_PREFS "/data/user/0/com.scenens.foreground/shared_prefs/scenens.xml"
#define DEFAULT_RELAY_BASE "/data/user/0/com.scenens.foreground"
#define SCENE_FG_VERSION "3.1.18"

#define BINDER_MAP_SIZE (1024 * 1024)
#define REPLY_DATA_MAX 8192
#define REPLY_OFFSET_MAX 8
#define IO_MAX 65536

static volatile sig_atomic_t g_running = 1;
static void on_signal(int sig) { (void)sig; g_running = 0; }

static int64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (int64_t)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}
static int64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

/* ------------------------------------------------------------------ */
/* Raw binder client                                                   */
/* ------------------------------------------------------------------ */

struct binder_conn {
    int fd;
    uint8_t *map;
    uint8_t *rbuf;
    uint32_t atms_handle;
    uint32_t power_handle;
};

struct reply {
    uint8_t data[REPLY_DATA_MAX];
    size_t size;
    binder_uintptr_t buffer_ptr;
    size_t offsets[REPLY_OFFSET_MAX];
    size_t n_offsets;
};

static int binder_open(struct binder_conn *b) {
    memset(b, 0, sizeof(*b));
    b->fd = open("/dev/binder", O_RDWR | O_CLOEXEC);
    if (b->fd < 0) return -1;
    b->map = mmap(NULL, BINDER_MAP_SIZE, PROT_READ, MAP_PRIVATE | MAP_NORESERVE, b->fd, 0);
    if (b->map == MAP_FAILED) {
        close(b->fd);
        b->fd = -1;
        return -1;
    }
    b->rbuf = malloc(IO_MAX);
    if (!b->rbuf) return -1;
    struct binder_version ver;
    memset(&ver, 0, sizeof(ver));
    if (ioctl(b->fd, BINDER_VERSION, &ver) < 0) return -1;
    return 0;
}

static void binder_close(struct binder_conn *b) {
    if (b->rbuf) free(b->rbuf);
    if (b->map && b->map != MAP_FAILED) munmap(b->map, BINDER_MAP_SIZE);
    if (b->fd >= 0) close(b->fd);
    memset(b, 0, sizeof(*b));
    b->fd = -1;
}

static void put_u32(uint8_t *buf, size_t *off, uint32_t v) {
    memcpy(buf + *off, &v, 4);
    *off += 4;
}
static void put_string16(uint8_t *buf, size_t *off, size_t cap, const char *s) {
    size_t len = strlen(s);
    if (*off + 4 + (len + 1) * 2 > cap) return;
    put_u32(buf, off, (uint32_t)len);
    for (size_t i = 0; i < len; i++) {
        uint16_t c = (uint16_t)(unsigned char)s[i];
        memcpy(buf + *off, &c, 2);
        *off += 2;
    }
    uint16_t z = 0;
    memcpy(buf + *off, &z, 2);
    *off += 2;
    while ((*off & 3) && *off < cap) buf[(*off)++] = 0;
}
static void put_interface_token(uint8_t *buf, size_t *off, size_t cap, const char *iface) {
    put_u32(buf, off, 0x80000000u);
    put_u32(buf, off, 0xffffffffu);
    put_u32(buf, off, 0x53595354u);
    put_string16(buf, off, cap, iface);
}

static int binder_free_reply(struct binder_conn *b, struct reply *rep) {
    if (!rep->buffer_ptr) return 0;
    uint8_t wbuf[16];
    uint32_t cmd = BC_FREE_BUFFER;
    binder_uintptr_t ptr = rep->buffer_ptr;
    memcpy(wbuf, &cmd, 4);
    memcpy(wbuf + 4, &ptr, sizeof(ptr));
    struct binder_write_read bwr;
    memset(&bwr, 0, sizeof(bwr));
    bwr.write_size = 12;
    bwr.write_buffer = (binder_uintptr_t)wbuf;
    int rc = ioctl(b->fd, BINDER_WRITE_READ, &bwr);
    rep->buffer_ptr = 0;
    return rc;
}

static int binder_transact(struct binder_conn *b, uint32_t handle, uint32_t code,
                           const uint8_t *data, size_t data_size, struct reply *rep) {
    uint8_t wbuf[8 + sizeof(struct binder_transaction_data)];
    memset(wbuf, 0, sizeof(wbuf));
    memset(rep, 0, sizeof(*rep));
    struct binder_transaction_data tr;
    memset(&tr, 0, sizeof(tr));
    tr.target.handle = handle;
    tr.code = code;
    tr.data_size = data_size;
    tr.offsets_size = 0;
    tr.data.ptr.buffer = (binder_uintptr_t)data;
    tr.data.ptr.offsets = 0;
    uint32_t cmd = BC_TRANSACTION;
    memcpy(wbuf, &cmd, 4);
    memcpy(wbuf + 4, &tr, sizeof(tr));
    size_t write_size = 4 + sizeof(tr);

    for (int iter = 0; iter < 20; iter++) {
        memset(b->rbuf, 0, IO_MAX);
        struct binder_write_read bwr;
        memset(&bwr, 0, sizeof(bwr));
        bwr.write_size = write_size;
        bwr.write_buffer = (binder_uintptr_t)wbuf;
        bwr.read_size = IO_MAX;
        bwr.read_buffer = (binder_uintptr_t)b->rbuf;
        if (ioctl(b->fd, BINDER_WRITE_READ, &bwr) < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        write_size = 0;
        size_t pos = 0;
        while (pos + 4 <= bwr.read_consumed) {
            uint32_t rcmd;
            memcpy(&rcmd, b->rbuf + pos, 4);
            pos += 4;
            if (rcmd == BR_NOOP || rcmd == BR_TRANSACTION_COMPLETE || rcmd == BR_SPAWN_LOOPER) {
                continue;
            }
            if (rcmd == BR_REPLY) {
                struct binder_transaction_data rtr;
                if (pos + sizeof(rtr) > bwr.read_consumed) return -1;
                memcpy(&rtr, b->rbuf + pos, sizeof(rtr));
                pos += sizeof(rtr);
                size_t n = rtr.data_size;
                if (n > REPLY_DATA_MAX) n = REPLY_DATA_MAX;
                if (n && rtr.data.ptr.buffer) {
                    memcpy(rep->data, (void *)(uintptr_t)rtr.data.ptr.buffer, n);
                }
                rep->size = n;
                rep->buffer_ptr = rtr.data.ptr.buffer;
                rep->n_offsets = 0;
                if (rtr.offsets_size && rtr.data.ptr.offsets) {
                    size_t count = rtr.offsets_size / sizeof(binder_size_t);
                    if (count > REPLY_OFFSET_MAX) count = REPLY_OFFSET_MAX;
                    binder_size_t *offs = (binder_size_t *)(uintptr_t)rtr.data.ptr.offsets;
                    for (size_t i = 0; i < count; i++) rep->offsets[i] = (size_t)offs[i];
                    rep->n_offsets = count;
                }
                return 0;
            }
            if (rcmd == BR_DEAD_REPLY || rcmd == BR_FAILED_REPLY || rcmd == BR_FROZEN_REPLY) {
                return -1;
            }
            if (rcmd == BR_ERROR) {
                return -1;
            }
            return -1;
        }
    }
    return -1;
}

static int binder_ref_handle(struct binder_conn *b, uint32_t handle) {
    uint8_t wbuf[16];
    struct binder_write_read bwr;
    uint32_t cmd = BC_INCREFS;
    memcpy(wbuf, &cmd, 4);
    memcpy(wbuf + 4, &handle, 4);
    memset(&bwr, 0, sizeof(bwr));
    bwr.write_size = 8;
    bwr.write_buffer = (binder_uintptr_t)wbuf;
    if (ioctl(b->fd, BINDER_WRITE_READ, &bwr) < 0) return -1;
    cmd = BC_ACQUIRE;
    memcpy(wbuf, &cmd, 4);
    memcpy(wbuf + 4, &handle, 4);
    memset(&bwr, 0, sizeof(bwr));
    bwr.write_size = 8;
    bwr.write_buffer = (binder_uintptr_t)wbuf;
    if (ioctl(b->fd, BINDER_WRITE_READ, &bwr) < 0) return -1;
    return 0;
}

static int binder_get_service(struct binder_conn *b, const char *name, uint32_t *handle_out) {
    uint8_t data[512];
    size_t off = 0;
    memset(data, 0, sizeof(data));
    put_interface_token(data, &off, sizeof(data), "android.os.IServiceManager");
    put_string16(data, &off, sizeof(data), name);
    struct reply rep;
    if (binder_transact(b, 0, 1 /* getService */, data, off, &rep) < 0) return -1;
    int ok = -1;
    if (rep.size >= 4) {
        int32_t status;
        memcpy(&status, rep.data, 4);
        if (status == 0) {
            for (size_t i = 0; i < rep.n_offsets; i++) {
                size_t o = rep.offsets[i];
                if (o + sizeof(struct flat_binder_object) > rep.size) continue;
                struct flat_binder_object fbo;
                memcpy(&fbo, rep.data + o, sizeof(fbo));
                if (fbo.hdr.type == BINDER_TYPE_HANDLE) {
                    *handle_out = fbo.handle;
                    if (binder_ref_handle(b, fbo.handle) == 0) ok = 0;
                    break;
                }
            }
        }
    }
    binder_free_reply(b, &rep);
    return ok;
}

static int32_t read_i32(const uint8_t *buf, size_t *off, size_t size, int *ok) {
    if (*off + 4 > size) { *ok = 0; return 0; }
    int32_t v;
    memcpy(&v, buf + *off, 4);
    *off += 4;
    return v;
}

static void skip_string8(const uint8_t *buf, size_t *off, size_t size, int *ok) {
    int32_t len = read_i32(buf, off, size, ok);
    if (!*ok || len < 0) return;
    size_t bytes = (size_t)len + 1;
    if (*off + bytes > size) { *ok = 0; return; }
    *off += bytes;
    while ((*off & 3) && *off < size) (*off)++;
}

static void read_string16(const uint8_t *buf, size_t *off, size_t size,
                          char *out, size_t out_size, int *ok) {
    if (out_size) out[0] = 0;
    int32_t len = read_i32(buf, off, size, ok);
    if (!*ok) return;
    if (len < 0) return;
    size_t bytes = (size_t)len * 2 + 2;
    if (*off + bytes > size) { *ok = 0; return; }
    size_t n = (size_t)len;
    if (n >= out_size) n = out_size ? out_size - 1 : 0;
    for (size_t i = 0; i < n; i++) {
        uint16_t c;
        memcpy(&c, buf + *off + i * 2, 2);
        out[i] = (char)(c & 0xff);
    }
    if (out_size) out[n] = 0;
    *off += bytes;
    while ((*off & 3) && *off < size) (*off)++;
}

static int is_valid_pkg(const char *pkg) {
    if (!pkg || !*pkg) return 0;
    if (!isalpha((unsigned char)pkg[0])) return 0;
    int dots = 0;
    int prev_dot = 0;
    size_t len = strlen(pkg);
    if (len > 200 || pkg[len - 1] == '.') return 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)pkg[i];
        if (c == '.') {
            if (prev_dot) return 0;
            prev_dot = 1;
            dots++;
        } else if (isalnum(c) || c == '_') {
            prev_dot = 0;
        } else {
            return 0;
        }
    }
    return dots > 0;
}

static int is_ignored_pkg(const char *pkg) {
    return strcmp(pkg, "com.android.systemui") == 0 ||
           strcmp(pkg, "NotificationShade") == 0 ||
           strcmp(pkg, "StatusBar") == 0;
}

static int query_top_package(struct binder_conn *b, char *out, size_t out_size) {
    if (!b->atms_handle) {
        if (binder_get_service(b, "activity_task", &b->atms_handle) < 0) return -1;
    }
    uint8_t data[256];
    size_t off = 0;
    memset(data, 0, sizeof(data));
    put_interface_token(data, &off, sizeof(data), "android.app.IActivityTaskManager");
    struct reply rep;
    if (binder_transact(b, b->atms_handle, 0x56 /* getTopVisibleActivity */, data, off, &rep) < 0) {
        b->atms_handle = 0;
        return -1;
    }
    int ok = 1;
    size_t p = 0;
    int32_t ex = read_i32(rep.data, &p, rep.size, &ok);
    int32_t present = ok ? read_i32(rep.data, &p, rep.size, &ok) : 0;
    int result = -1;
    if (ok && ex == 0 && present == 1) {
        skip_string8(rep.data, &p, rep.size, &ok);          /* action */
        int32_t uri_type = read_i32(rep.data, &p, rep.size, &ok);
        if (ok && uri_type == 0) {
            skip_string8(rep.data, &p, rep.size, &ok);      /* type */
            skip_string8(rep.data, &p, rep.size, &ok);      /* identifier */
            (void)read_i32(rep.data, &p, rep.size, &ok);    /* flags */
            (void)read_i32(rep.data, &p, rep.size, &ok);    /* extended flags */
            skip_string8(rep.data, &p, rep.size, &ok);      /* package */
            char pkg[256];
            char cls[512];
            read_string16(rep.data, &p, rep.size, pkg, sizeof(pkg), &ok);
            if (ok) read_string16(rep.data, &p, rep.size, cls, sizeof(cls), &ok);
            if (ok && is_valid_pkg(pkg) && !is_ignored_pkg(pkg)) {
                snprintf(out, out_size, "%s", pkg);
                result = 0;
            }
        }
    }
    binder_free_reply(b, &rep);
    return result;
}

static int query_interactive(struct binder_conn *b, int *out) {
    if (!b->power_handle) {
        if (binder_get_service(b, "power", &b->power_handle) < 0) return -1;
    }
    uint8_t data[256];
    size_t off = 0;
    memset(data, 0, sizeof(data));
    put_interface_token(data, &off, sizeof(data), "android.os.IPowerManager");
    struct reply rep;
    if (binder_transact(b, b->power_handle, 0x11 /* isInteractive */, data, off, &rep) < 0) {
        b->power_handle = 0;
        return -1;
    }
    int ok = 1;
    size_t p = 0;
    int32_t ex = read_i32(rep.data, &p, rep.size, &ok);
    int32_t value = ok ? read_i32(rep.data, &p, rep.size, &ok) : 0;
    binder_free_reply(b, &rep);
    if (!ok || ex != 0) return -1;
    *out = value != 0 ? 1 : 0;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Small file/config helpers                                           */
/* ------------------------------------------------------------------ */

static ssize_t read_small_file(const char *path, char *buf, size_t max) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t n = read(fd, buf, max - 1);
    close(fd);
    if (n < 0) return -1;
    buf[n] = 0;
    return n;
}

static int copy_selinux_ctx(const char *src, const char *dst) {
    char ctx[512];
    ssize_t n = getxattr(src, "security.selinux", ctx, sizeof(ctx));
    if (n <= 0) return -1;
    return setxattr(dst, "security.selinux", ctx, (size_t)n, 0);
}

static int ensure_dir(const char *path, uid_t uid, gid_t gid, mode_t mode, const char *ctx_src) {
    struct stat st;
    if (stat(path, &st) == 0) return 0;
    if (mkdir(path, mode) != 0 && errno != EEXIST) return -1;
    if (chown(path, uid, gid) != 0) { /* best effort */ }
    chmod(path, mode);
    if (ctx_src) copy_selinux_ctx(ctx_src, path);
    return 0;
}

static int write_file_secure(const char *path, const char *content, size_t len,
                             const char *ctx_src, uid_t uid, gid_t gid, mode_t mode) {
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    size_t done = 0;
    while (done < len) {
        ssize_t n = write(fd, content + done, len - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            close(fd);
            unlink(tmp);
            return -1;
        }
        done += (size_t)n;
    }
    close(fd);
    if (chown(tmp, uid, gid) != 0) { /* best effort */ }
    chmod(tmp, mode);
    if (ctx_src) copy_selinux_ctx(ctx_src, tmp);
    if (rename(tmp, path) != 0) {
        unlink(tmp);
        return -1;
    }
    return 0;
}

static float parse_float_pref(const char *buf, const char *key, float fallback) {
    char needle[128];
    snprintf(needle, sizeof(needle), "name=\"%s\"", key);
    const char *p = strstr(buf, needle);
    if (!p) return fallback;
    p = strstr(p, "value=\"");
    if (!p) return fallback;
    p += 7;
    char *end = NULL;
    float v = strtof(p, &end);
    if (end == p) return fallback;
    if (v < 0.1f) v = 0.1f;
    if (v > 3600.0f) v = 3600.0f;
    return v;
}

static int parse_bool_pref(const char *buf, const char *key, int fallback) {
    char needle[128];
    snprintf(needle, sizeof(needle), "name=\"%s\"", key);
    const char *p = strstr(buf, needle);
    if (!p) return fallback;
    p = strstr(p, "value=\"");
    if (!p) return fallback;
    p += 7;
    if (strncmp(p, "true", 4) == 0 || p[0] == '1') return 1;
    if (strncmp(p, "false", 5) == 0 || p[0] == '0') return 0;
    return fallback;
}

/* ------------------------------------------------------------------ */
/* Process helpers                                                     */
/* ------------------------------------------------------------------ */

static int scene_process_alive(void) {
    DIR *d = opendir("/proc");
    if (!d) return 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (!isdigit((unsigned char)de->d_name[0])) continue;
        char path[300];
        snprintf(path, sizeof(path), "/proc/%s/cmdline", de->d_name);
        char cmd[256];
        ssize_t n = read_small_file(path, cmd, sizeof(cmd));
        if (n <= 0) continue;
        if (strstr(cmd, SCENE_PKG) && (cmd[0] == SCENE_PKG[0])) {
            /* exact package or package:process */
            size_t l = strlen(SCENE_PKG);
            if (cmd[l] == 0 || cmd[l] == ':') {
                closedir(d);
                return 1;
            }
        }
    }
    closedir(d);
    return 0;
}

static void spawn_wake_scene(int provider_fallback) {
    pid_t pid = fork();
    if (pid != 0) return;
    if (!provider_fallback) {
        execl("/system/bin/cmd", "cmd", "activity", "start-service", "-n",
              "com.omarea.vtools/.services.EditorFileService", (char *)NULL);
    } else {
        execl("/system/bin/content", "content", "query", "--uri",
              "content://com.omarea.vtools.SceneFreezeProvider", (char *)NULL);
    }
    _exit(127);
}

/* ------------------------------------------------------------------ */
/* Main state                                                          */
/* ------------------------------------------------------------------ */

struct state {
    const char *files_dir;
    const char *data_dir;
    const char *prefs_file;
    const char *relay_base;
    int no_wake;
    int once;
    int verbose;
    int last_fake;
    float last_interval;
    char last_pkg[256];
    int64_t last_screen_on;
    int64_t wake_pending_at;
    int last_interactive;
    int64_t last_status_write;
    char last_status_body[1024];
};

static void legacy_cleanup(void) {
    static const char *legacy[] = {
        "/data/local/tmp/scenens_foreground",
        "/data/local/tmp/scenens_interval",
        "/data/local/tmp/scenens_fake_accessibility",
        "/data/local/tmp/scenens_screen_on",
        "/data/local/tmp/scenens_watch.pid",
        "/data/local/tmp/scenens_watch_supervisor.pid",
        "/data/local/tmp/scenens_restart_ack",
        NULL
    };
    for (int i = 0; legacy[i]; i++) unlink(legacy[i]);
}

static int write_scene_file(struct state *st, const char *name, const char *content,
                            uid_t uid, gid_t gid) {
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/%s", st->files_dir, name);
    return write_file_secure(path, content, strlen(content), st->files_dir, uid, gid, 0600);
}

static void write_status(struct state *st, const char *fg, int scene_alive, int force) {
    if (!st->relay_base) return;
    struct stat base_st;
    if (stat(st->relay_base, &base_st) != 0) return;
    char files_dir[PATH_MAX];
    snprintf(files_dir, sizeof(files_dir), "%s/files", st->relay_base);
    if (ensure_dir(files_dir, base_st.st_uid, base_st.st_gid, 0700, st->relay_base) != 0) return;

    char body[768];
    snprintf(body, sizeof(body), "v=1\nfg=%s\nscene=%d\npid=%d\ndata=%s\nmod=%s\n",
             (fg && *fg) ? fg : "-", scene_alive ? 1 : 0, (int)getpid(),
             st->data_dir ? st->data_dir : "-", SCENE_FG_VERSION);
    int64_t now = now_ms();
    if (!force && now - st->last_status_write < 2000 && strcmp(body, st->last_status_body) == 0) return;
    snprintf(st->last_status_body, sizeof(st->last_status_body), "%s", body);
    st->last_status_write = now;

    char full[1024];
    snprintf(full, sizeof(full), "v=1\nts=%lld\nfg=%s\nscene=%d\npid=%d\ndata=%s\nmod=%s\n",
             (long long)now, (fg && *fg) ? fg : "-", scene_alive ? 1 : 0, (int)getpid(),
             st->data_dir ? st->data_dir : "-", SCENE_FG_VERSION);
    char path[PATH_MAX + 32];
    snprintf(path, sizeof(path), "%s/relay_status", files_dir);
    write_file_secure(path, full, strlen(full), st->relay_base, base_st.st_uid, base_st.st_gid, 0600);
}

static int sync_settings(struct state *st, struct binder_conn *b, uid_t files_uid, gid_t files_gid) {
    char prefs[16384];
    char interval_str[64];
    char fake_str[16];
    float interval = 0.5f;
    int fake = 0;
    if (read_small_file(st->prefs_file, prefs, sizeof(prefs)) > 0) {
        interval = parse_float_pref(prefs, "interval_seconds", 0.5f);
        fake = parse_bool_pref(prefs, "fake_accessibility", 0);
    }
    snprintf(interval_str, sizeof(interval_str), "%.2f\n", interval);
    snprintf(fake_str, sizeof(fake_str), "%d\n", fake);
    if (interval != st->last_interval) {
        if (write_scene_file(st, "scenens_interval", interval_str, files_uid, files_gid) == 0)
            st->last_interval = interval;
    }
    if (fake != st->last_fake) {
        if (write_scene_file(st, "scenens_fake_accessibility", fake_str, files_uid, files_gid) == 0)
            st->last_fake = fake;
        char persist[PATH_MAX];
        snprintf(persist, sizeof(persist), "%s/fake_accessibility", st->data_dir);
        write_file_secure(persist, fake_str, strlen(fake_str), NULL, 0, 0, 0600);
    }
    (void)b;
    return (int)(interval * 1000.0f + 0.5f);
}

int main(int argc, char **argv) {
    struct state st;
    char files_buf[PATH_MAX], data_buf[PATH_MAX], prefs_buf[PATH_MAX], relay_buf[PATH_MAX];
    snprintf(files_buf, sizeof(files_buf), "%s", DEFAULT_FILES_DIR);
    snprintf(data_buf, sizeof(data_buf), "%s", DEFAULT_DATA_DIR);
    snprintf(prefs_buf, sizeof(prefs_buf), "%s", DEFAULT_PREFS);
    snprintf(relay_buf, sizeof(relay_buf), "%s", DEFAULT_RELAY_BASE);
    memset(&st, 0, sizeof(st));
    st.files_dir = files_buf;
    st.data_dir = data_buf;
    st.prefs_file = prefs_buf;
    st.relay_base = relay_buf;
    st.last_interval = -1.0f;
    st.last_fake = -1;
    st.last_interactive = -1;
    st.last_status_write = -100000;
    st.last_screen_on = -1;
    st.wake_pending_at = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--files") == 0 && i + 1 < argc) snprintf(files_buf, sizeof(files_buf), "%s", argv[++i]);
        else if (strcmp(argv[i], "--data") == 0 && i + 1 < argc) snprintf(data_buf, sizeof(data_buf), "%s", argv[++i]);
        else if (strcmp(argv[i], "--prefs") == 0 && i + 1 < argc) snprintf(prefs_buf, sizeof(prefs_buf), "%s", argv[++i]);
        else if (strcmp(argv[i], "--relay-base") == 0 && i + 1 < argc) snprintf(relay_buf, sizeof(relay_buf), "%s", argv[++i]);
        else if (strcmp(argv[i], "--no-wake") == 0) st.no_wake = 1;
        else if (strcmp(argv[i], "--once") == 0) st.once = 1;
        else if (strcmp(argv[i], "--verbose") == 0) st.verbose = 1;
    }

    /* Hide the process name and command line arguments from casual scans. */
    if (argv[0] && strlen(argv[0]) >= strlen(PROCESS_NAME)) {
        size_t l = strlen(argv[0]);
        memset(argv[0], 0, l);
        memcpy(argv[0], PROCESS_NAME, strlen(PROCESS_NAME));
    }
    for (int i = 1; i < argc; i++) {
        if (argv[i]) memset(argv[i], 0, strlen(argv[i]));
    }
    prctl(PR_SET_NAME, PROCESS_NAME, 0, 0, 0);

    umask(077);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGHUP, SIG_IGN);
    signal(SIGCHLD, SIG_IGN);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);

    char lock_path[PATH_MAX], pid_path[PATH_MAX];
    snprintf(lock_path, sizeof(lock_path), "%s/scene_fg.lock", st.data_dir);
    snprintf(pid_path, sizeof(pid_path), "%s/scene_fg.pid", st.data_dir);
    int lock_fd = open(lock_path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock_fd < 0) return 1;
    if (flock(lock_fd, LOCK_EX | LOCK_NB) != 0) {
        close(lock_fd);
        return 0;
    }

    char pid_buf[32];
    int pid_len = snprintf(pid_buf, sizeof(pid_buf), "%d\n", (int)getpid());
    int pid_fd = open(pid_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (pid_fd >= 0) {
        ssize_t wr = write(pid_fd, pid_buf, (size_t)pid_len);
        (void)wr;
        close(pid_fd);
    }

    struct binder_conn b;
    if (binder_open(&b) != 0) {
        if (st.verbose) fprintf(stderr, "scene-fg: binder open failed: %s\n", strerror(errno));
        /* keep trying in loop if not once */
    }

    legacy_cleanup();

    struct stat files_st;
    uid_t files_uid = 0;
    gid_t files_gid = 0;
    int have_files = (stat(st.files_dir, &files_st) == 0);
    if (have_files) {
        files_uid = files_st.st_uid;
        files_gid = files_st.st_gid;
        /* seed last_pkg from existing file so we do not rewrite it needlessly */
        char path[PATH_MAX];
        snprintf(path, sizeof(path), "%s/foreground", st.files_dir);
        if (read_small_file(path, st.last_pkg, sizeof(st.last_pkg)) > 0) {
            char *nl = strchr(st.last_pkg, '\n');
            if (nl) *nl = 0;
        }
    }

    int64_t last_loop = 0;
    while (g_running) {
        int64_t loop_now = now_ms();
        if (!have_files || (loop_now - last_loop > 5000)) {
            if (stat(st.files_dir, &files_st) == 0) {
                have_files = 1;
                files_uid = files_st.st_uid;
                files_gid = files_st.st_gid;
            }
            last_loop = loop_now;
        }

        int interval_ms = 500;
        if (have_files) {
            interval_ms = sync_settings(&st, &b, files_uid, files_gid);
            if (interval_ms < 100) interval_ms = 100;
            if (interval_ms > 3600000) interval_ms = 3600000;
        }

        if (b.fd >= 0) {
            char pkg[256];
            if (query_top_package(&b, pkg, sizeof(pkg)) == 0) {
                if (st.verbose) fprintf(stderr, "scene-fg: top=%s\n", pkg);
                if (strcmp(pkg, st.last_pkg) != 0) {
                    if (have_files) {
                        if (write_scene_file(&st, "foreground", pkg, files_uid, files_gid) == 0) {
                            char rev[32];
                            snprintf(rev, sizeof(rev), "%lld\n", (long long)now_ns());
                            write_scene_file(&st, "foreground_rev", rev, files_uid, files_gid);
                            snprintf(st.last_pkg, sizeof(st.last_pkg), "%s", pkg);
                        }
                    }
                }
            }

            int interactive = 0;
            if (query_interactive(&b, &interactive) == 0) {
                if (st.last_interactive == 0 && interactive == 1 && have_files) {
                    char rev[32];
                    snprintf(rev, sizeof(rev), "%lld\n", (long long)now_ns());
                    write_scene_file(&st, "scenens_screen_on", rev, files_uid, files_gid);
                    /* Force a generation refresh for the same foreground app. */
                    char gen[32];
                    snprintf(gen, sizeof(gen), "%lld\n", (long long)now_ns());
                    write_scene_file(&st, "foreground_rev", gen, files_uid, files_gid);
                    if (!st.no_wake && !scene_process_alive()) {
                        spawn_wake_scene(0);
                        st.wake_pending_at = now_ms() + 1000;
                    }
                    st.last_screen_on = now_ms();
                }
                st.last_interactive = interactive;
            }

            if (st.wake_pending_at && now_ms() >= st.wake_pending_at) {
                st.wake_pending_at = 0;
                if (!st.no_wake && !scene_process_alive()) spawn_wake_scene(1);
            }

            write_status(&st, st.last_pkg, scene_process_alive(), 0);
        }

        if (st.once) break;

        struct timespec ts;
        ts.tv_sec = interval_ms / 1000;
        ts.tv_nsec = (long)(interval_ms % 1000) * 1000000L;
        nanosleep(&ts, NULL);
        if (!g_running) break;
    }

    if (b.fd >= 0) binder_close(&b);
    unlink(pid_path);
    close(lock_fd);
    return 0;
}
