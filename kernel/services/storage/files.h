/* Pods' private files, on LittleFS in the port's file area (STO-01..04). Every change is
 * complete or not made at all, even if the power goes during it. */
#ifndef EMBRIN_FILES_H
#define EMBRIN_FILES_H

#include <stdbool.h>
#include <stdint.h>

#define FILES_NAME_MAX 31U            /* letters of a file name */
/* Kept back for LittleFS and the system log; all the rest is for whoever needs it. */
#define FILES_RESERVE (128U * 1024U)

/* Errors; every function returns zero or more when it succeeds. */
#define FILES_ERR_NONE (-1)  /* no file system, or it could not be used */
#define FILES_ERR_NAME (-2)  /* a name that is not allowed */
#define FILES_ERR_MISSING (-3)
#define FILES_ERR_FULL (-4)  /* no room left */

/* Adds a line to /system/log.txt; the one before is kept as log.old. */
void files_log(const char *line);
/* Forgets the mounted state; the next use mounts again. */
void files_reset(void);
/* Reads up to len bytes from offset; returns how many, 0 at the end. */
int32_t files_read(const char *pod, const char *name, uint32_t offset, void *buffer, uint32_t len);
/* Writes len bytes at offset, making or lengthening the file; returns len. */
int32_t files_write(const char *pod, const char *name, uint32_t offset, const void *data,
                    uint32_t len);
/* Replaces the whole file; returns len. */
int32_t files_save(const char *pod, const char *name, const void *data, uint32_t len);
/* Returns a file's size. */
int32_t files_size(const char *pod, const char *name);
/* Removes a file; returns 0. */
int32_t files_remove(const char *pod, const char *name);
/* Copies the name of the Pod's file number index; returns its length. */
int32_t files_list(const char *pod, uint32_t index, char name[FILES_NAME_MAX + 1U]);
/* Returns the free bytes, shared by all Pods. */
int32_t files_room(void);
/* Used and total bytes of the whole area (STO-04); false if there is no file system yet. */
bool files_usage(uint32_t *used, uint32_t *total);

#endif
