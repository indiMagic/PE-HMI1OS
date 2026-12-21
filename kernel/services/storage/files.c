#include "files.h"

#include <stdio.h>
#include <string.h>

#include "embrin/port.h"
#include "lfs.h"

#define CACHE 512U
#define PROGRAM 32U
#define LOG_KEEP (64U * 1024U)
#define PATH_MAX_LEN 80U /* "/data/" + Pod name + "/" + file name */

static lfs_t fs;
static bool mounted;
static uint8_t read_cache[CACHE], program_cache[CACHE], file_cache[CACHE];
static uint32_t lookahead[8];

static int block_read(const struct lfs_config *c, lfs_block_t block, lfs_off_t off, void *buffer,
                      lfs_size_t size)
{
    (void)c;
    return port_fs_read(block, off, buffer, size) ? 0 : LFS_ERR_IO;
}

static int block_program(const struct lfs_config *c, lfs_block_t block, lfs_off_t off,
                         const void *buffer, lfs_size_t size)
{
    (void)c;
    return port_fs_program(block, off, buffer, size) ? 0 : LFS_ERR_IO;
}

static int block_erase(const struct lfs_config *c, lfs_block_t block)
{
    (void)c;
    return port_fs_erase(block) ? 0 : LFS_ERR_IO;
}

static int block_sync(const struct lfs_config *c)
{
    (void)c;
    return 0; /* the port returns only once the flash has finished */
}

static struct lfs_config config = {
    .read = block_read,
    .prog = block_program,
    .erase = block_erase,
    .sync = block_sync,
    .read_size = 16,
    .prog_size = PROGRAM,
    .cache_size = CACHE,
    .lookahead_size = sizeof lookahead,
    .block_cycles = 500,
    .read_buffer = read_cache,
    .prog_buffer = program_cache,
    .lookahead_buffer = lookahead,
};

static const struct lfs_file_config file_config = {.buffer = file_cache};

/* Formatting destroys what is there, so it is allowed only where nothing but a format that was
 * cut off can be: every block after the two superblock blocks is blank. */
static bool may_format(void)
{
    uint8_t part[64];

    for (uint32_t block = 2; block < config.block_count; block++) {
        for (uint32_t off = 0; off < config.block_size; off += sizeof part) {
            if (!port_fs_read(block, off, part, sizeof part)) {
                return false;
            }
            for (uint32_t i = 0; i < sizeof part; i++) {
                if (part[i] != 0xFFU) {
                    return false;
                }
            }
        }
    }
    return true;
}

static bool mount(void)
{
    if (mounted) {
        return true;
    }
    uint32_t size = 0;
    config.block_count = port_fs_blocks(&size);
    config.block_size = size;
    if (config.block_count == 0) {
        return false;
    }
    if (lfs_mount(&fs, &config) != 0) {
        if (!may_format()) {
            port_log("Files: the area holds other data; not formatting it");
            return false;
        }
        if (lfs_format(&fs, &config) != 0 || lfs_mount(&fs, &config) != 0) {
            port_log("Files: formatting failed");
            return false;
        }
        port_log("Files: new file system made");
    }
    mounted = true;
    (void)lfs_mkdir(&fs, "/system"); /* STO-02; already there after the first time */
    (void)lfs_mkdir(&fs, "/data");
    (void)lfs_mkdir(&fs, "/media"); /* pictures and music */
    return true;
}

void files_reset(void)
{
    mounted = false;
}

void files_log(const char *line)
{
    lfs_file_t file;
    struct lfs_info info;

    if (!mount()) {
        return;
    }
    if (lfs_stat(&fs, "/system/log.txt", &info) == 0 && info.size > LOG_KEEP) {
        (void)lfs_rename(&fs, "/system/log.txt", "/system/log.old");
    }
    if (lfs_file_opencfg(&fs, &file, "/system/log.txt", LFS_O_WRONLY | LFS_O_CREAT | LFS_O_APPEND,
                         &file_config) == 0) {
        (void)lfs_file_write(&fs, &file, line, strlen(line));
        (void)lfs_file_write(&fs, &file, "\n", 1);
        (void)lfs_file_close(&fs, &file);
    }
}

static bool allowed(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == ' ' || c == '.' || c == '_' || c == '-';
}

/* The Pod's folder, "/data/<name>". */
static void folder(const char *pod, char path[PATH_MAX_LEN])
{
    int n = snprintf(path, PATH_MAX_LEN, "/data/%.31s", pod[0] != '\0' ? pod : "_");
    for (int i = 6; i < n; i++) {
        if (!allowed(path[i]) || path[i] == '.') {
            path[i] = '_';
        }
    }
}

/* Mounts and builds the full path; a name can never leave the Pod's folder (STO-03). */
static int32_t path_of(const char *pod, const char *name, char path[PATH_MAX_LEN])
{
    const size_t length = strlen(name);

    if (length == 0 || length > FILES_NAME_MAX || strcmp(name, ".") == 0 ||
        strcmp(name, "..") == 0) {
        return FILES_ERR_NAME;
    }
    for (size_t i = 0; i < length; i++) {
        if (!allowed(name[i])) {
            return FILES_ERR_NAME;
        }
    }
    if (!mount()) {
        return FILES_ERR_NONE;
    }
    folder(pod, path);
    const size_t end = strlen(path);
    path[end] = '/';
    memcpy(path + end + 1U, name, length + 1U);
    return 0;
}

static int32_t error(int result)
{
    return result == LFS_ERR_NOENT ? FILES_ERR_MISSING
           : result == LFS_ERR_NOSPC ? FILES_ERR_FULL : FILES_ERR_NONE;
}

/* Bytes that can still be added. There is no share per Pod: storage goes where it is needed. */
static uint32_t free_bytes(void)
{
    const lfs_ssize_t blocks = lfs_fs_size(&fs);
    const uint32_t total = config.block_count * config.block_size;
    const uint32_t taken = blocks < 0 ? total : (uint32_t)blocks * config.block_size + FILES_RESERVE;

    return taken < total ? total - taken : 0U;
}

static uint32_t size_of(const char *path)
{
    struct lfs_info info;
    return lfs_stat(&fs, path, &info) == 0 ? info.size : 0U;
}

int32_t files_read(const char *pod, const char *name, uint32_t offset, void *buffer, uint32_t len)
{
    char path[PATH_MAX_LEN];
    lfs_file_t file;
    int32_t result = path_of(pod, name, path);

    if (result < 0) {
        return result;
    }
    int status = lfs_file_opencfg(&fs, &file, path, LFS_O_RDONLY, &file_config);
    if (status != 0) {
        return error(status);
    }
    lfs_ssize_t got = 0;
    if (offset < (uint32_t)lfs_file_size(&fs, &file)) {
        got = lfs_file_seek(&fs, &file, (lfs_soff_t)offset, LFS_SEEK_SET) < 0
                  ? LFS_ERR_IO : lfs_file_read(&fs, &file, buffer, len);
    }
    (void)lfs_file_close(&fs, &file);
    return got < 0 ? FILES_ERR_NONE : (int32_t)got;
}

/* The change reaches the flash as a whole when the file is closed. */
static int32_t put(const char *pod, const char *name, uint32_t offset, const void *data,
                   uint32_t len, bool replace)
{
    char path[PATH_MAX_LEN];
    lfs_file_t file;
    int32_t result = path_of(pod, name, path);

    if (result < 0) {
        return result;
    }
    /* Checked first, so that a hopeless write does not fill the flash before failing. */
    const uint32_t old = size_of(path);
    const uint32_t total = config.block_count * config.block_size;
    const uint32_t end = offset > total || len > total ? total + 1U : offset + len;
    if (end > total || (end > old && end - old > free_bytes())) {
        return FILES_ERR_FULL;
    }
    char home[PATH_MAX_LEN];
    folder(pod, home);
    (void)lfs_mkdir(&fs, home);
    int status = lfs_file_opencfg(&fs, &file, path,
                                  LFS_O_WRONLY | LFS_O_CREAT | (replace ? LFS_O_TRUNC : 0),
                                  &file_config);
    if (status != 0) {
        return error(status);
    }
    if (lfs_file_seek(&fs, &file, (lfs_soff_t)offset, LFS_SEEK_SET) < 0) {
        status = LFS_ERR_IO;
    } else {
        const lfs_ssize_t written = lfs_file_write(&fs, &file, data, len);
        status = written < 0 ? (int)written : 0;
    }
    /* After a failed write LittleFS keeps the old contents when the file is closed. */
    const int closed = lfs_file_close(&fs, &file);
    status = status != 0 ? status : closed;
    return status != 0 ? error(status) : (int32_t)len;
}

int32_t files_write(const char *pod, const char *name, uint32_t offset, const void *data,
                    uint32_t len)
{
    return put(pod, name, offset, data, len, false);
}

int32_t files_save(const char *pod, const char *name, const void *data, uint32_t len)
{
    return put(pod, name, 0, data, len, true);
}

int32_t files_size(const char *pod, const char *name)
{
    char path[PATH_MAX_LEN];
    struct lfs_info info;
    const int32_t result = path_of(pod, name, path);

    if (result < 0) {
        return result;
    }
    const int status = lfs_stat(&fs, path, &info);
    return status != 0 ? error(status) : (int32_t)info.size;
}

int32_t files_remove(const char *pod, const char *name)
{
    char path[PATH_MAX_LEN];
    const int32_t result = path_of(pod, name, path);

    if (result < 0) {
        return result;
    }
    const int status = lfs_remove(&fs, path);
    return status != 0 ? error(status) : 0;
}

int32_t files_list(const char *pod, uint32_t index, char name[FILES_NAME_MAX + 1U])
{
    char path[PATH_MAX_LEN];
    lfs_dir_t dir;
    struct lfs_info info;
    int32_t result = FILES_ERR_MISSING;

    if (!mount()) {
        return FILES_ERR_NONE;
    }
    folder(pod, path);
    if (lfs_dir_open(&fs, &dir, path) != 0) {
        return result;
    }
    while (lfs_dir_read(&fs, &dir, &info) > 0) {
        if (info.type == LFS_TYPE_REG && index-- == 0) {
            snprintf(name, FILES_NAME_MAX + 1U, "%.31s", info.name);
            result = (int32_t)strlen(name);
            break;
        }
    }
    (void)lfs_dir_close(&fs, &dir);
    return result;
}

int32_t files_room(void)
{
    return mount() ? (int32_t)free_bytes() : FILES_ERR_NONE;
}

bool files_usage(uint32_t *used, uint32_t *total)
{
    if (!mounted) {
        return false;
    }
    const lfs_ssize_t blocks = lfs_fs_size(&fs);
    if (blocks < 0) {
        return false;
    }
    *used = (uint32_t)blocks * config.block_size;
    *total = config.block_count * config.block_size;
    return true;
}
