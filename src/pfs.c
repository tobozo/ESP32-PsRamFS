/*\

  MIT License

  Copyright (c) 2021-now tobozo

  Permission is hereby granted, free of charge, to any person obtaining a copy
  of this software and associated documentation files (the "Software"), to deal
  in the Software without restriction, including without limitation the rights
  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
  copies of the Software, and to permit persons to whom the Software is
  furnished to do so, subject to the following conditions:

  The above copyright notice and this permission notice shall be included in all
  copies or substantial portions of the Software.

  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
  SOFTWARE.

\*/

#include "sdkconfig.h"

#if defined CONFIG_LOG_COLORS
  #undef CONFIG_LOG_COLORS // this is on by default and breaks logging
  #endif
#include "esp_log.h"

// This warning was confusing and has been removed
// #if defined BOARD_HAS_PSRAM || defined CONFIG_SPIRAM_SUPPORT
//   #warning "Will use PSRAM or heap"
// #elif !defined CONFIG_SPIRAM_SUPPORT
//   #warning "No SPIRAM detected, will use heap"
// #endif

#include "esp_idf_version.h"

// for SPIRAM detection support
#if (ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)) // IDF 5+
  // esp_spiram migrated to esp_psram
  #include "esp_psram.h"

  // esp_spiram obsolete?
  #if (ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)) // IDF 5.5+
    // https://github.com/espressif/esp-idf/blob/master/docs/en/migration-guides/release-5.x/5.0/system.rst#psram
    #undef BOARD_HAS_PSRAM
  #endif

  #if !defined CONFIG_SPIRAM && defined CONFIG_SPIRAM_SUPPORT
    #define CONFIG_SPIRAM_SUPPORT CONFIG_SPIRAM
  #endif

#else

  #ifdef CONFIG_IDF_CMAKE     // IDF 4+
    #if CONFIG_IDF_TARGET_ESP32 // ESP32/PICO-D4
      #include "esp32/spiram.h"
    #elif CONFIG_IDF_TARGET_ESP32S2
      #include "esp32s2/spiram.h"
      #include "esp32s2/rom/cache.h"
    #elif CONFIG_IDF_TARGET_ESP32S3
      #include "esp32s3/spiram.h"
      #include "esp32s3/rom/cache.h"
    #else // CONFIG_IDF_TARGET_ESP32P4
      // psram mapping is seamless on P4, no need to load external spiram component
      #undef BOARD_HAS_PSRAM
    #endif

  #else // ESP32 Before IDF 4.0

    #include "esp_spiram.h"

  #endif // CONFIG_IDF_CMAKE

#endif // IDF 5+

// for later support
#if __has_include("esp_arduino_version.h")
  #include "esp_arduino_version.h"
#endif

#if __has_include("esp_idf_version.h")
  #include "esp_idf_version.h"
#endif

#include "pfs.h"
#include "esp_vfs.h"

// ESP_LOG* functions always whining about signedness :(
#pragma GCC diagnostic ignored "-Wformat"

// for debug
static const char TAG[] = "esp_psramfs";
// this is more of a preference, lack of detection will have psram disabled
bool pfs_psram_enabled = true;
// these are the defaults in the optimal scenario (psram detected), otherwise
// overwritten
size_t pfs_alloc_block_size = 4096;
int pfs_max_items = 256;

size_t pfs_partition_size = 0;
char *pfs_partition_label;
char *pfs_base_path;

// files and directories holders, an array with [pfs_max_items] items
// initialized when vfs is registered
pfs_file_t **pfs_files;
pfs_dir_t **pfs_dirs;

// choosing the alloc system (should defaut to psram but who knows)

// using psram
void *p_malloc(size_t size) {
  return heap_caps_malloc(size, MALLOC_CAP_SPIRAM);
}
void *p_calloc(size_t n, size_t size) {
  return heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM);
}
void *p_realloc(void *ptr, size_t size) {
  return heap_caps_realloc(ptr, size, MALLOC_CAP_SPIRAM);
}
uint32_t p_free() { return heap_caps_get_free_size(MALLOC_CAP_SPIRAM); }
// using iram
void *i_malloc(size_t size) { return heap_caps_malloc(size, MALLOC_CAP_8BIT); }
void *i_calloc(size_t n, size_t size) {
  return heap_caps_calloc(n, size, MALLOC_CAP_8BIT);
}
void *i_realloc(void *ptr, size_t size) {
  return heap_caps_realloc(ptr, size, MALLOC_CAP_8BIT);
}
uint32_t i_free() { return heap_caps_get_free_size(MALLOC_CAP_8BIT); }
// aliases
void *(*pfs_malloc)(size_t size);
void *(*pfs_calloc)(size_t n, size_t size);
void *(*pfs_realloc)(void *ptr, size_t size);
uint32_t (*pfs_free_mem)(void);

pfs_file_t **pfs_get_files();
pfs_dir_t **pfs_get_dirs();
int pfs_get_max_items();
void pfs_set_max_items( size_t max_items); // applies to both files and directories
size_t pfs_get_block_size();
void pfs_set_block_size(
    size_t block_size); // smaller value = more calls to realloc()
size_t pfs_get_partition_size();
void pfs_set_partition_size(size_t size);
bool pfs_get_psram();
void pfs_set_psram(bool use);
size_t pfs_used_bytes();
void pfs_init(const char *partition_label);
void pfs_deinit();
void pfs_init_dirs();
int pfs_next_file_avail();
int pfs_next_dir_avail();
int pfs_find_file(const char *path);
int pfs_find_dir(const char *path);
const char *pfs_flags_conv_str(int m);
int pfs_flags_conv(int m);
int pfs_stat(const char *path, struct stat *stat_);
pfs_file_t *pfs_fopen(const char *path, int flags, int mode);
size_t pfs_fread(uint8_t *buf, size_t size, size_t count, pfs_file_t *stream);
size_t pfs_fwrite(const uint8_t *buf, size_t size, size_t count, pfs_file_t *stream);
int pfs_fflush(pfs_file_t *stream);
int pfs_fseek(pfs_file_t *stream, off_t offset, pfs_seek_mode mode);
size_t pfs_ftell(pfs_file_t *stream);
void pfs_fclose(pfs_file_t *stream);
int pfs_unlink(const char *path);
void pfs_clean_files();
int pfs_rename(const char *from, const char *to);
pfs_dir_t *pfs_opendir(const char *path);
int pfs_mkdir(const char *path);
int pfs_rmdir(const char *path);
struct dirent *pfs_readdir(pfs_dir_t *dir);
void pfs_closedir(pfs_dir_t *dir);
void pfs_rewinddir(pfs_dir_t *dir);
int pfs_dir_add_item(int dir_id, struct dirent *item);
int pfs_dir_remove_item(int dir_id, int item_id, unsigned char d_type);
int pfs_dir_free_items(int dir_id);

void pfs_free();

int vfs_pfs_fopen(const char *path, int flags, int mode);
ssize_t vfs_pfs_read(int fd, void *dst, size_t size);
ssize_t vfs_pfs_write(int fd, const void *data, size_t size);
int vfs_pfs_close(int fd);
int vfs_pfs_fsync(int fd);
int vfs_pfs_stat(const char *path, struct stat *st);
int vfs_pfs_fstat(int fd, struct stat *st);
off_t vfs_pfs_lseek(int fd, off_t offset, int mode);
int vfs_pfs_unlink(const char *path);
int vfs_pfs_rename(const char *src, const char *dst);
int vfs_pfs_rmdir(const char *name);
int vfs_pfs_mkdir(const char *name, mode_t mode);
DIR *vfs_pfs_opendir(const char *name);
struct dirent *vfs_pfs_readdir(DIR *pdir);
int vfs_pfs_closedir(DIR *pdir);

esp_err_t esp_vfs_pfs_register(const esp_vfs_pfs_conf_t *conf);
esp_err_t esp_vfs_pfs_format(const char *partition_label);
esp_err_t esp_vfs_pfs_unregister(const char *base_path);


static bool pfs_path_equals(const char *raw, const char *stored) {
  if (!raw || !stored) return false;
  size_t r = 0, s = 0;
  while (raw[r] != '\0' && stored[s] != '\0') {
    if (raw[r] != stored[s]) return false;
    char c = raw[r];
    r++;
    s++;
    if (c == '/') {
      while (raw[r] == '/') r++; // Skip consecutive slashes in input
    }
  }
  // Ignore trailing slashes on raw input (unless root "/")
  while (r > 1 && raw[r] == '/') r++;
  return (raw[r] == '\0' && stored[s] == '\0');
}


static char *pfs_basename(char *path) {
  // based on gnu_basename()
  char *base = strrchr(path, '/');
  return base ? base + 1 : path;
}

static char *pfs_dirname(char *path) {
  static const char dot[] = ".";
  char *last_slash;
  /* Find last '/'.  */
  last_slash = path != NULL ? strrchr(path, '/') : NULL;
  if (last_slash != NULL && last_slash != path && last_slash[1] == '\0') {
    /* Determine whether all remaining characters are slashes.  */
    char *runp;
    for (runp = last_slash; runp != path; --runp)
      if (runp[-1] != '/')
        break;
    /* The '/' is the last character, we have to look further.  */
    if (runp != path)
      last_slash = (char *)memrchr(path, '/', runp - path);
  }
  if (last_slash != NULL) {
    /* Determine whether all remaining characters are slashes.  */
    char *runp;
    for (runp = last_slash; runp != path; --runp)
      if (runp[-1] != '/')
        break;
    /* Terminate the path.  */
    if (runp == path) {
      /* The last slash is the first character in the string.  We have to
          return "/".  As a special case we have to return "//" if there
          are exactly two slashes at the beginning of the string.  See
          XBD 4.10 Path Name Resolution for more information.  */
      if (last_slash == path + 1)
        ++last_slash;
      else
        last_slash = path + 1;
    } else
      last_slash = runp;
    last_slash[0] = '\0';
  } else
    /* This assignment is ill-designed but the XPG specs require to
       return a string containing "." in any case no directory part is
       found and so a static and constant string is required.  */
    path = (char *)dot;
  return path;
}

#ifndef strdupa
#define strdupa(a) strcpy((char *)alloca(strlen(a) + 1), a)
#endif
// create traversing directories from a path
static int pfs_mkpath(char *name) {
  if (!name)
    return -1;
  if (strlen(name) == 1 && name[0] == '/')
    return 0;
  pfs_mkpath(pfs_dirname(strdupa(name)));
  return pfs_mkdir(name);
}

// create traversing directories from a file name, return directory ID if found
int pfs_mkdirp(const char *from_filename) {
  assert(from_filename);
  int pathlen = strlen(from_filename);
  if (pathlen <= 1) {
    ESP_LOGE(TAG, "Cowardly refusing to create root path");
    return 0;
  }
  char *tmp_path = (char *)pfs_calloc(pathlen + 1, sizeof(char));
  if (tmp_path == NULL) {
    ESP_LOGE( TAG, "[OOM?] Can't alloc %d bytes for creating recursive directories to %s", pathlen, from_filename);
    return -1;
  }
  snprintf(tmp_path, pathlen + 1, "%s", from_filename);

  for (size_t i = 0; i < pathlen; i++) {
    if (!isprint((int)from_filename[i]) != 0) {
      ESP_LOGW( TAG, "Non printable char detected in path %s at offset %d, setting null", from_filename, i);
      // return -1;
      tmp_path[i] = '\0';
      break;
    }
  }
  if (tmp_path[1] == '\0') {
    ESP_LOGW(TAG, "Source 'filename' is the '/' folder");
    free(tmp_path);
    return 0;
  }

  char *dir_name = pfs_dirname(tmp_path);

  if (dir_name == NULL) {
    ESP_LOGE(TAG, "pfs_dirname returned NULL when given %s speculated from %s", tmp_path, from_filename);
    free(tmp_path);
    return 0;
  }

  if (dir_name[0] == '/' && dir_name[1] == '\0') {
    // No need to create '/' folder
    free(tmp_path);
    return 0;
  }

  int dir_id = pfs_find_dir(dir_name);

  if (dir_id < 0) {
    ESP_LOGD(TAG, "Recursively creating %s subfolder(s) for path %s", dir_name, tmp_path);
    dir_id = pfs_mkpath(dir_name);
  } else {
    ESP_LOGD(TAG, "Folder %s already exists for path %s", dir_name, tmp_path);
  }

  free(tmp_path);
  return dir_id;
}

pfs_file_t **pfs_get_files() { return pfs_files; }

pfs_dir_t **pfs_get_dirs() { return pfs_dirs; }

int pfs_get_max_items() { return pfs_max_items; }

void pfs_set_max_items(size_t max_items) {
  ESP_LOGD(TAG, "Setting max items to %d", pfs_max_items);
  pfs_max_items = max_items;
}

size_t pfs_get_block_size() { return pfs_alloc_block_size; }

void pfs_set_block_size(size_t block_size) {
  ESP_LOGD(TAG, "Setting alloc block size to %d", block_size);
  pfs_alloc_block_size = block_size;
}

void pfs_set_alloc_functions() {
#if defined BOARD_HAS_PSRAM
  if (esp_spiram_init() != ESP_OK) {
    ESP_LOGE(TAG, "Can't init psram :-(");
    pfs_psram_enabled = false;
  }
  if (pfs_psram_enabled) {
    ESP_LOGE(TAG, "pfs will auto use p_*alloc");
    pfs_malloc = p_malloc;
    pfs_realloc = p_realloc;
    pfs_calloc = p_calloc;
    pfs_free_mem = p_free;
    pfs_set_block_size(4096);
  } else {
    ESP_LOGE(TAG, "pfs will use i_*alloc");
    pfs_malloc = i_malloc;
    pfs_realloc = i_realloc;
    pfs_calloc = i_calloc;
    pfs_free_mem = i_free;
    pfs_set_block_size(512);
  }
#else // ! BOARD_HAS_PSRAM

  size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  if (psram_free > 0) {
    pfs_psram_enabled = true;
    ESP_LOGE(TAG, "pfs will use p_*alloc");
    pfs_malloc = p_malloc;
    pfs_realloc = p_realloc;
    pfs_calloc = p_calloc;
    pfs_free_mem = p_free;
    pfs_set_block_size(4096);
  } else {
    ESP_LOGE(TAG, "pfs will use i_*alloc");
    pfs_psram_enabled = false;
    pfs_malloc = i_malloc;
    pfs_realloc = i_realloc;
    pfs_calloc = i_calloc;
    pfs_free_mem = i_free;
    #if defined CONFIG_SPIRAM_SUPPORT
      pfs_set_block_size(4096);
    #else
      pfs_set_block_size(512);
    #endif
  }
#endif
}

void pfs_set_psram(bool use) {
  ESP_LOGD(TAG, "%s psram...", use ? "Enabling" : "Disabling");
  pfs_psram_enabled = use;
}

bool pfs_get_psram() { return pfs_psram_enabled; }

void pfs_set_partition_size(size_t size) { pfs_partition_size = size; }

size_t pfs_get_partition_size() { return pfs_partition_size; }

void pfs_deinit() {
  if (pfs_base_path != NULL) {
    esp_vfs_pfs_unregister(pfs_base_path);
  }
}

void pfs_init(const char *partition_label) {
  pfs_set_psram(pfs_psram_enabled);
  pfs_set_alloc_functions();

  ESP_LOGD(TAG, "[%d] bytes free before running init", pfs_free_mem());

  pfs_files = (pfs_file_t **)pfs_calloc(pfs_max_items, sizeof(pfs_file_t *));
  if (pfs_files == NULL) {
    ESP_LOGE(TAG, "Unable to init pfs for %d items, halting", pfs_max_items);
    while (1)
      ;
  }
  for (int i = 0; i < pfs_max_items; i++) {
    pfs_files[i] = (pfs_file_t *)pfs_calloc(1, sizeof(pfs_file_t));
    if (pfs_files[i] == NULL) {
      ESP_LOGE(TAG, "Unable to init pfs, halting");
      while (1)
        ;
    }
  }

  ESP_LOGD(TAG, "Init files OK");

  // this may be redundant with vfs properties
  if (pfs_partition_label != NULL)
    free(pfs_partition_label);
  pfs_partition_label = (char *)calloc(1, strlen(partition_label) + 1);
  snprintf((char *)pfs_partition_label, strlen(partition_label) + 1, "%s",
           partition_label);

  if (pfs_base_path != NULL)
    free(pfs_base_path);
  pfs_base_path = (char *)calloc(1, strlen(partition_label) + 2);
  snprintf((char *)pfs_base_path, strlen(partition_label) + 2, "/%s",
           partition_label);

  pfs_init_dirs();

  ESP_LOGD(TAG, "[%d] bytes free after init", pfs_free_mem());
}

void pfs_init_dirs() {
  pfs_dirs = (pfs_dir_t **)pfs_calloc(pfs_max_items, sizeof(pfs_dir_t *));
  if (pfs_dirs == NULL) {
    ESP_LOGE(TAG, "Unable to init pfs, halting");
    while (1)
      ;
  }
  for (int i = 0; i < pfs_max_items; i++) {
    pfs_dirs[i] = (pfs_dir_t *)pfs_calloc(1, sizeof(pfs_dir_t));
    if (pfs_dirs[i] == NULL) {
      ESP_LOGE(TAG, "Unable to init pfs, halting");
      while (1)
        ;
    }
  }
  pfs_mkdir("/");
  ESP_LOGD(TAG, "Init dirs OK");
}

int pfs_next_file_avail() {
  int res = 0;
  if (pfs_files != NULL) {
    for (int i = 0; i < pfs_max_items; i++) {
      if (pfs_files[i]->name == NULL) {
        ESP_LOGV(TAG, "File Slot %d out of %d is free [r]", i, pfs_max_items);
        return i;
      }
    }
    ESP_LOGE(TAG, "Too many files created.");
  } else {
    ESP_LOGE(TAG, "No allocated space for files");
  }
  return res;
}

int pfs_next_dir_avail() {
  int res = 0;
  if (pfs_dirs != NULL) {
    for (int i = 0; i < pfs_max_items; i++) {
      if (pfs_dirs[i]->name == NULL) {
        ESP_LOGV(TAG, "Dir Slot %d out of %d is free [r]", i, pfs_max_items);
        return i;
      }
    }
    ESP_LOGE(TAG, "Too many dirs created, halting");
    while (1)
      ;
  } else {
    ESP_LOGE(TAG, "No allocated space for dirs");
  }
  return res;
}

int pfs_find_file(const char *path) {
  if (pfs_files != NULL) {
    for (int i = 0; i < pfs_max_items; i++) {
      if (pfs_files[i]->name == NULL)
        continue;
      if (pfs_path_equals(path, pfs_files[i]->name)) {
        return i;
      }
    }
  }
  return -1;
}

int pfs_find_dir(const char *path) {
  if (pfs_dirs != NULL) {
    for (int i = 0; i < pfs_max_items; i++) {
      if (pfs_dirs[i]->name == NULL)
        continue;
      if (pfs_path_equals(path, pfs_dirs[i]->name)) {
        return i;
      }
    }
    // ESP_LOGD(TAG, "Dir %s not found", path);
  } else {
    ESP_LOGW(TAG, "Call on pfs_find_dir() before pfs_dirs are allocated");
  }
  return -1;
}

size_t pfs_used_bytes() {
  size_t totalsize = 0;
  if (pfs_files != NULL) {
    for (int i = 0; i < pfs_max_items; i++) {
      if (pfs_files[i]->name != NULL) {
        // totalsize += pfs_files[i]->size;
        totalsize += pfs_files[i]->memsize;
        // ESP_LOGV(TAG, "Adding %d bytes from %s (total=%d)",
        // pfs_files[i]->size, pfs_files[i]->name, totalsize );
      }
    }
  } else {
    ESP_LOGW(TAG, "Call on used_bytes() before pfs_files are allocated");
  }
  return totalsize;
}

int pfs_stat(const char *path, struct stat *stat_) {
  assert(path);

  memset(stat_, 0, sizeof(*stat_));

  if (path == NULL) {
    ESP_LOGW(TAG, "NOT stating for null path");
    return 1;
  }

  int file_id = pfs_find_file(path);
  if (file_id > -1) {
    stat_->st_size = pfs_files[file_id]->size;
    stat_->st_mode = S_IRWXU | S_IRWXG | S_IRWXO | S_IFREG;
    ESP_LOGV(TAG, "stating for DT_REG(%s) success (size=%d)", path,
             pfs_files[file_id]->size);
    return 0;
  } else {
    ESP_LOGV(TAG, "stating for DT_REG(%s) no pass", path);
  }

  int dir_id = pfs_find_dir(path);
  if (dir_id > -1) {
    stat_->st_size = 0;
    stat_->st_mode = S_IRWXU | S_IRWXG | S_IRWXO | S_IFDIR;
    ESP_LOGV(TAG, "stating for DT_DIR(%s) success", path);
    return 0;
  } else {
    ESP_LOGV(TAG, "stating for DT_DIR(%s) no pass", path);
  }

  stat_->st_mode = DT_UNKNOWN;

  return 1;
}

const char *pfs_flags_conv_str(int m) {
  if ((m & O_WRONLY) && (m & O_TRUNC)) {
    ESP_LOGV(TAG, "mode conv to w");
    return "w";
  }
  if ((m & O_RDWR) && (m & O_TRUNC)) {
    ESP_LOGV(TAG, "mode conv to w+");
    return "w+";
  }
  if (m & O_RDWR) {
    ESP_LOGV(TAG, "mode conv to r+");
    return "r+";
  }
  if (m & O_WRONLY) {
    ESP_LOGV(TAG, "mode conv to a");
    return "a";
  }
  if (m & O_RDWR) {
    ESP_LOGV(TAG, "mode conv to a+");
    return "a+";
  }
  if (m & O_RDONLY) {
    ESP_LOGV(TAG, "mode conv to r");
    return "r";
  }
  return "r";
}

int pfs_flags_conv(int m) {
  int pfs_flags = 0;
  if (m == O_APPEND) {
    ESP_LOGV(TAG, "O_APPEND");
    pfs_flags |= PFS_O_APPEND;
  }
  if (m == O_RDONLY) {
    ESP_LOGV(TAG, "O_RDONLY");
    pfs_flags |= PFS_O_RDONLY;
  }
  if (m & O_WRONLY) {
    ESP_LOGV(TAG, "O_WRONLY");
    pfs_flags |= PFS_O_WRONLY;
  }
  if (m & O_RDWR) {
    ESP_LOGV(TAG, "O_RDWR");
    pfs_flags |= PFS_O_RDWR;
  }
  if (m & O_EXCL) {
    ESP_LOGV(TAG, "O_EXCL");
    pfs_flags |= PFS_O_EXCL;
  }
  if (m & O_CREAT) {
    ESP_LOGV(TAG, "O_CREAT");
    pfs_flags |= PFS_O_CREAT;
  }
  if (m & O_TRUNC) {
    ESP_LOGV(TAG, "O_TRUNC");
    pfs_flags |= PFS_O_TRUNC;
  }
  return pfs_flags;
}

pfs_file_t *pfs_fopen(const char *path, int flags, int fmode) {

  if (path == NULL) {
    ESP_LOGE(TAG, "Invalid path");
    return NULL;
  } else {
    ESP_LOGV(TAG, "Valid path :%s, flags = 0x%04x, mode = 0x%04x", path, flags,
             fmode);
  }

  const char *mode = pfs_flags_conv_str(flags);
  int newflags = pfs_flags_conv(flags);

  int file_id = pfs_find_file(path);

  if (file_id > -1) {

    // ESP_LOGV(TAG, "Old flags: 0x%08x, New flags: 0x%08x",
    // pfs_files[file_id]->flags, newflags ); pfs_files[file_id]->flags =
    // newflags;

    // existing file
    if (mode) {
      switch (mode[0]) {
      case 'a': // seek end
        ESP_LOGV(TAG, "Append to index :%d (mode=%s)", pfs_files[file_id]->size,
                 mode);
        pfs_fseek(/*(FILE*)*/ pfs_files[file_id], 0, pfs_seek_end);
        pfs_files[file_id]->index = pfs_ftell(/*(FILE*)*/ pfs_files[file_id]);
        break;
      case 'w': // truncate
        ESP_LOGV(TAG, "Truncate (mode=%s)", mode);
        if (pfs_files[file_id]->bytes != NULL) {
          free(pfs_files[file_id]->bytes);
          pfs_files[file_id]->bytes = NULL;
        }
        pfs_files[file_id]->index = 0;
        pfs_files[file_id]->size = 0;
        pfs_files[file_id]->memsize = 0;
        break;
      case 'r':
        ESP_LOGV(TAG, "Read (mode=%s)", mode);
        pfs_files[file_id]->index = 0;
        break;
      default:
        ESP_LOGV(TAG, "Unchanged index (mode=%s)", mode);
        break;
      }
    }
    ESP_LOGV(TAG, "file exists: %s (mode %s, dir #%d)", path, mode,
             pfs_files[file_id]->dir_id);
    return pfs_files[file_id];
  }

  if (mode && (mode[0] != 'r' || mode[1] == '+')) {
    // new file, write mode
    int fileslot = pfs_next_file_avail();

    if (fileslot < 0 || pfs_files[fileslot] == NULL) {
      ESP_LOGE(TAG, "alloc fail!");
      return NULL;
    }

    if (pfs_files[fileslot]->name != NULL) { // uh-oh this should not happen
      ESP_LOGE(TAG, "Name from file slot #%d is now null, freeing", fileslot);
      free(pfs_files[fileslot]->name);
    }
    int pathlen = strlen(path);

    pfs_files[fileslot]->name = (char *)pfs_malloc(pathlen + 1);
    if (pfs_files[fileslot]->name == NULL) {
      ESP_LOGE(TAG, "alloc fail!");
      return NULL;
    }

    memcpy(pfs_files[fileslot]->name, path, pathlen + 1);
    pfs_files[fileslot]->index = 0; // default truncate
    pfs_files[fileslot]->size = 0;
    pfs_files[fileslot]->file_id = fileslot;
    // pfs_files[fileslot]->flags = newflags;
    ESP_LOGD(TAG, "file created: %s (mode: %s, flags: 0x%08x)", path, mode,
             newflags);

    int dir_id = pfs_mkdirp(path); // create recurs dir if needed, return parent dir

    if (dir_id > -1) {
      // add this file to its directory's items list
      struct dirent *item =
          (struct dirent *)pfs_calloc(1, sizeof(struct dirent));
      item->d_ino = fileslot;
      snprintf(item->d_name, 256, "%s", pfs_basename((char *)path));
      item->d_type = DT_REG;

      if (pfs_dir_add_item(dir_id, item) < 0) {
        ESP_LOGE(TAG, "Can't assign %s to a dir", path);
      } else {
        pfs_files[fileslot]->dir_id = dir_id;
      }

    } else {
      ESP_LOGE(TAG, "Can't assign %s to a dir", path);
    }

    return pfs_files[fileslot];
  }

  // 'path' is invalid file or is a directory
  return NULL;
}

size_t pfs_fread(uint8_t *buf, size_t size, size_t count, pfs_file_t *stream) {
  size_t to_read;

  // Integer overflow protection
  if ((0 < size) && (count > SIZE_MAX / size)) {
    ESP_LOGE(TAG, "Integer overflow: size * count would exceed SIZE_MAX");
    return 0;
  }

  to_read = size * count;

  if ((stream->index + to_read) >= stream->size) {
    if (stream->index <= stream->size) {
      to_read = stream->size - stream->index;
      if (to_read == 0)
        return 0;
    } else {
      ESP_LOGE(TAG,
               "Attempted to read %d out of bounds bytes at index %d of %d",
               to_read, stream->index, stream->size);
      return 0;
    }
  }
  memcpy(buf, &stream->bytes[stream->index], to_read);
  if (to_read > 1) {
    ESP_LOGV(TAG, "(%d, %d) Reading %d byte(s) at index %d of %d", size, count,
             to_read, stream->index, stream->size);
  } else {
    char out[2] = {0, 0};
    out[0] = buf[0];
    ESP_LOGV(TAG, "(%d, %d) Reading %d byte(s) at index %d of %d (%s)", size,
             count, to_read, stream->index, stream->size, out);
  }
  stream->index += to_read;
  return to_read;
}

size_t pfs_fwrite(const uint8_t *buf, size_t size, size_t count,
                  pfs_file_t *stream) {
  size_t to_write;

  // Integer overflow protection
  if ((0 < size) && (count > SIZE_MAX / size)) {
    ESP_LOGE(TAG, "Integer overflow: size * count would exceed SIZE_MAX");
    return -1;
  }

  to_write = size * count;

  if (stream->index + to_write >= stream->memsize) {

    size_t used_bytes = pfs_used_bytes();

    if (stream->bytes == NULL) {
      if (pfs_partition_size > 0 &&
          used_bytes + pfs_alloc_block_size > pfs_partition_size) {
        ESP_LOGE(TAG,
                 "Not enough memory left, cowardly aborting (partition "
                 "size=%d, used_bytes=%d, needs %d bytes)",
                 pfs_partition_size, used_bytes,
                 used_bytes + pfs_alloc_block_size);
        return -1;
      }
      ESP_LOGV(TAG, "Allocating %d bytes to write %d bytes",
               pfs_alloc_block_size, to_write);
      stream->bytes =
          (char *)pfs_calloc(1, pfs_alloc_block_size /*, sizeof(char) */);
      stream->memsize = pfs_alloc_block_size;
      used_bytes += pfs_alloc_block_size;
    }
    while (stream->index + to_write >= stream->memsize) {
      if (pfs_partition_size > 0 &&
          used_bytes + pfs_alloc_block_size > pfs_partition_size) {
        ESP_LOGE(TAG,
                 "Not enough memory left, cowardly aborting (partition "
                 "size=%d, used_bytes=%d wants %d bytes)",
                 pfs_partition_size, used_bytes,
                 used_bytes + pfs_alloc_block_size);
        return -1;
      }
      ESP_LOGV(TAG,
               "[bytes free:%d] Reallocating %d bytes to write %d bytes at "
               "index %d/%d => %d",
               pfs_free_mem(), pfs_alloc_block_size, to_write, stream->index,
               stream->size, stream->index + pfs_alloc_block_size);
      ESP_LOGV(
          TAG,
          "stream->bytes = (char*)realloc( %d, %d ); (when %d/%d bytes free)",
          stream->memsize, stream->memsize + pfs_alloc_block_size,
          pfs_free_mem(), pfs_partition_size);
      stream->bytes = (char *)pfs_realloc(
          stream->bytes, stream->memsize + pfs_alloc_block_size);
      stream->memsize += pfs_alloc_block_size;
      used_bytes += pfs_alloc_block_size;
    }
  } else {
    ESP_LOGV(TAG,
             "Writing %d bytes at index %d of %d (no realloc, memsize = %d)",
             to_write, stream->index, stream->size, stream->memsize);
  }

  // There should be a check here to make sure this write does not exceed the
  // file maximum size
  memcpy(&stream->bytes[stream->index], buf, to_write);
  stream->index += to_write;

  if (stream->index > stream->size) {
    stream->size = stream->index;
  }

  return to_write;
}

int pfs_fflush(pfs_file_t *stream) {
  ESP_LOGW(TAG, "[FIXME] Flushing (actually does nothing)");
  return 0;
}

int pfs_fseek(pfs_file_t *stream, off_t offset, pfs_seek_mode mode) {
  if (offset < 0)
    offset = 0; // dafuq ?

  switch (mode) {
  case pfs_seek_set: // 0
    if (offset < stream->size) {
      stream->index = offset;
      ESP_LOGV(TAG,
               "Seeking mode #%d (seekset) with offset(%d)/size(%d)/index(%d)",
               mode, (int)offset, stream->size, stream->index);
    } else {
      stream->index = stream->size;
      ESP_LOGE(TAG,
               "Seeking mode #%d (seekset) with capped "
               "offset(%d)/size(%d)/index(%d)",
               mode, (int)offset, stream->size, stream->index);
      return -1;
    }
    break;
  case pfs_seek_cur: // 1
    if (stream->index + offset <= stream->size) {
      stream->index += offset;
      ESP_LOGV(TAG,
               "Seeking mode #%d (seekcur) with offset(%d)/size(%d)/index(%d)",
               mode, (int)offset, stream->size, stream->index);
    } else {
      stream->index = stream->size;
      ESP_LOGE(TAG,
               "Seeking mode #%d (seekcur) with truncated "
               "offset(%d)/size(%d)/index(%d)",
               mode, (int)offset, stream->size, stream->index);
      return -1;
    }
    break;
  case pfs_seek_end: // 2
    if (offset == 0) {
      stream->index = stream->size;
    } else {
      if (offset <= stream->size) {
        stream->index = stream->size - offset;
      } else {
        stream->index = 0;
        ESP_LOGE(TAG,
                 "Seeking mode #%d (seekend) with truncated "
                 "offset(%d)/size(%d)/index(%d)",
                 mode, (int)offset, stream->size, stream->index);
        return -1;
      }
    }
    ESP_LOGV(TAG,
             "Seeking mode #%d (seekend) with offset(%d)/size(%d)/index(%d)",
             mode, (int)offset, stream->size, stream->index);
    break;
  }
  return 0;
}

size_t pfs_ftell(pfs_file_t *stream) {
  if (stream == NULL) {
    ESP_LOGE(TAG, "Invalid stream");
    return -1;
  }
  ESP_LOGD(TAG, "Ftelling index %d", stream->index);
  return stream->index;
}

void pfs_fclose(pfs_file_t *stream) {
  if (stream->size < 128) {
    ESP_LOGV(TAG, "Closing stream %s (%d bytes) contents: %s\n", stream->name,
             stream->size, (const char *)stream->bytes);
  } else {
    ESP_LOGV(TAG, "Closing stream %s (%d bytes)\n", stream->name, stream->size);
  }
  stream->index = 0;
  return;
}

int pfs_unlink(const char *path) {
  int file_id = pfs_find_file(path);
  if (file_id > -1) {
    if (pfs_files[file_id]->name != NULL &&
        pfs_files[file_id]->name[0] != '\0') {
      ESP_LOGV(TAG, "Freeing name for path %s", path);
      free(pfs_files[file_id]->name);
    }
    pfs_files[file_id]->name = NULL;

    if (pfs_files[file_id]->size > 0 && pfs_files[file_id]->bytes != NULL) {
      ESP_LOGV(TAG, "Freeing bytes for path %s", path);
      free(pfs_files[file_id]->bytes);
    }
    pfs_files[file_id]->bytes = NULL;
    pfs_files[file_id]->size = 0;
    pfs_files[file_id]->memsize = 0;
    pfs_files[file_id]->index = 0;
    pfs_files[file_id]->file_id = -1;

    int dir_id = pfs_files[file_id]->dir_id;
    if (dir_id > -1) {
      ESP_LOGD(TAG, "Removing item from folder #%d", dir_id);
      int new_items_count = pfs_dir_remove_item(dir_id, file_id, DT_REG);
      ESP_LOGD(TAG, "New folder items count: %d", new_items_count);
    } else {
      ESP_LOGE(TAG, "File %s isn't linked to a directory :-(", path);
    }

    ESP_LOGD(TAG, "Path %s unlinked successfully", path);
    return 0;
  }
  ESP_LOGW(TAG, "Path %s not found, can't unlink", path);
  return 1;
}

void pfs_free() {
  ESP_LOGD(TAG, "[%d] bytes available before free()", pfs_free_mem());

  if (pfs_files != NULL) {
    for (int i = 0; i < pfs_max_items; i++) {
      if (pfs_files[i]->name != NULL) {
        free(pfs_files[i]->name);
      }
      if (pfs_files[i]->bytes != NULL) {
        free(pfs_files[i]->bytes);
      }
      free(pfs_files[i]);
    }
    free(pfs_files);
    pfs_files = NULL;
  }
  ESP_LOGD(TAG, "[%d] bytes free after cleaning files", pfs_free_mem());

  if (pfs_dirs != NULL) {
    for (int i = 0; i < pfs_max_items; i++) {

      for (int j = 0; j < pfs_dirs[i]->itemscount; j++) {
        if (pfs_dirs[i]->items[j] != NULL) {
          free(pfs_dirs[i]->items[j]);
        }
      }
      // pfs_dir_free_items( i );
      if (pfs_dirs[i]->name != NULL) {
        free(pfs_dirs[i]->name);
        pfs_dirs[i]->name = NULL;
      }
      if (pfs_dirs[i] != NULL) {
        free(pfs_dirs[i]);
      }
    }
    free(pfs_dirs);
    pfs_dirs = NULL;
  }

  if (pfs_partition_label != NULL) {
    free(pfs_partition_label);
    pfs_partition_label = NULL;
  }
  if (pfs_base_path != NULL) {
    free(pfs_base_path);
    pfs_base_path = NULL;
  }

  ESP_LOGD(TAG, "[%d] bytes free after full cleanup", pfs_free_mem());
}

void pfs_clean_files() {
  if (pfs_files != NULL) {
    for (int i = 0; i < pfs_max_items; i++) {
      if (pfs_files[i]->name != NULL) {
        pfs_unlink(pfs_files[i]->name);
      }
    }
  }
}

int pfs_rename(const char *from, const char *to) {
  int   file_id = pfs_find_file(from);
  if (file_id > -1) {
    ESP_LOGD(TAG, "Renaming file #%d from '%s' to '%s'", file_id, from, to);

    // 1. Allocate and assign the new full path
    char *new_name = (char *)pfs_malloc(strlen(to) + 1);
    if (new_name == NULL) {
      ESP_LOGE(TAG, "alloc fail!");
      return -1;
    }
    memcpy(new_name, to, strlen(to) + 1);
    free(pfs_files[file_id]->name);
    pfs_files[file_id]->name = new_name;

    // 2. Remove the file entry from its old directory
    int old_dir_id = pfs_files[file_id]->dir_id;
    if (old_dir_id > -1) {
      pfs_dir_remove_item(old_dir_id, file_id, DT_REG);
    }

    // 3. Resolve (or create) the destination directory and attach the item
    int new_dir_id = pfs_mkdirp(to);
    if (new_dir_id > -1) {
      struct dirent *item = (struct dirent *)pfs_calloc(1, sizeof(struct dirent));
      if (item != NULL) {
        item->d_ino = file_id;
        snprintf(item->d_name, 256, "%s", pfs_basename((char *)to));
        item->d_type = DT_REG;

        if (pfs_dir_add_item(new_dir_id, item) < 0) {
          ESP_LOGE(TAG, "Can't assign %s to dir #%d", to, new_dir_id);
          free(item);
          pfs_files[file_id]->dir_id = -1;
          return -1;
        }
        pfs_files[file_id]->dir_id = new_dir_id;
      }
    } else {
      ESP_LOGE(TAG, "Can't resolve target directory for %s", to);
      pfs_files[file_id]->dir_id = -1;
      return -1;
    }

    return 0;
  }


  int dir_id = pfs_find_dir(from);
  if (dir_id > -1) {
    // 1. Refuse renaming root or moving a folder into its own subfolder
    if (dir_id == 0 || (strcmp(from, "/") == 0)) {
      ESP_LOGE(TAG, "Cannot rename root directory");
      return -1;
    }
    size_t from_len = strlen(from);
    if (strncmp(to, from, from_len) == 0 && to[from_len] == '/') {
      ESP_LOGE(TAG, "Cannot move directory '%s' inside itself ('%s')", from, to);
      return -1;
    }

    pfs_dir_t *dir = pfs_dirs[dir_id];

    // 2. Ensure destination parent directory exists
    int new_parent_id = pfs_mkdirp(to);
    if (new_parent_id < 0) {
      ESP_LOGE(TAG, "Can't resolve target parent directory for '%s'", to);
      return -1;
    }

    // 3. Allocate the new directory path before mutating anything
    size_t to_len = strlen(to);
    char *new_dir_name = (char *)pfs_malloc(to_len + 1);
    if (new_dir_name == NULL) {
      ESP_LOGE(TAG, "alloc fail!");
      return -1;
    }
    memcpy(new_dir_name, to, to_len + 1);

    // 4. Detach from old parent and attach to new parent
    if (dir->parent_dir != NULL) {
      pfs_dir_remove_item(dir->parent_dir->dir_id, dir_id, DT_DIR);
    }

    struct dirent *item = (struct dirent *)pfs_calloc(1, sizeof(struct dirent));
    if (item == NULL) {
      free(new_dir_name);
      ESP_LOGE(TAG, "alloc fail for dirent!");
      return -1;
    }
    item->d_ino = dir_id;
    item->d_type = DT_DIR;
    snprintf(item->d_name, 256, "%s", pfs_basename((char *)to));

    if (pfs_dir_add_item(new_parent_id, item) < 0) {
      free(item);
      free(new_dir_name);
      ESP_LOGE(TAG, "Can't attach '%s' to parent dir #%d", to, new_parent_id);
      return -1;
    }
    dir->parent_dir = pfs_dirs[new_parent_id];

    // 5. Update all descendant directories that start with "from/"
    for (int i = 0; i < pfs_max_items; i++) {
      if (i == dir_id || pfs_dirs[i]->name == NULL)
        continue;
      if (strncmp(pfs_dirs[i]->name, from, from_len) == 0 &&
          pfs_dirs[i]->name[from_len] == '/') {
        const char *suffix = pfs_dirs[i]->name + from_len; // includes leading '/'
        size_t updated_len = to_len + strlen(suffix) + 1;
        char *updated_path = (char *)pfs_malloc(updated_len);
        if (updated_path != NULL) {
          snprintf(updated_path, updated_len, "%s%s", to, suffix);
          free(pfs_dirs[i]->name);
          pfs_dirs[i]->name = updated_path;
        }
      }
    }

    // 6. Update all descendant files that start with "from/"
    for (int i = 0; i < pfs_max_items; i++) {
      if (pfs_files[i]->name == NULL)
        continue;
      if (strncmp(pfs_files[i]->name, from, from_len) == 0 &&
          pfs_files[i]->name[from_len] == '/') {
        const char *suffix = pfs_files[i]->name + from_len; // includes leading '/'
        size_t updated_len = to_len + strlen(suffix) + 1;
        char *updated_path = (char *)pfs_malloc(updated_len);
        if (updated_path != NULL) {
          snprintf(updated_path, updated_len, "%s%s", to, suffix);
          free(pfs_files[i]->name);
          pfs_files[i]->name = updated_path;
        }
      }
    }

    // 7. Commit the renamed directory's own name last (since `from` might alias `dir->name`)
    free(dir->name);
    dir->name = new_dir_name;

    return 0;
  }

  return -1;
}

pfs_dir_t *pfs_opendir(const char *path) {

  int file_id = pfs_find_file(path);
  if (file_id > -1) {
    ESP_LOGW(TAG,
             "Can't opendir(%s) as a file already exists with the same name",
             path);
    return NULL;
  }

  int dir_id = pfs_find_dir(path);
  if (dir_id > -1) {
    // directory exists
    pfs_dirs[dir_id]->pos = 0;
    return pfs_dirs[dir_id];
  }

  return NULL;
}

int pfs_dir_add_item(int dir_id, struct dirent *item) {
  if (pfs_dirs[dir_id] == NULL)
    return -1;
  int itemscount = pfs_dirs[dir_id]->itemscount;
  if (itemscount == 0) {
    pfs_dirs[dir_id]->items = (struct dirent **)pfs_malloc(sizeof(struct dirent *));
    if (pfs_dirs[dir_id]->items == NULL) {
      ESP_LOGE(TAG, "Can't alloc %d bytes for dir item #%d", sizeof(struct dirent *), dir_id);
      return -1;
    }
  } else {
    pfs_dirs[dir_id]->items = (struct dirent **)pfs_realloc( pfs_dirs[dir_id]->items, sizeof(struct dirent *) * (itemscount + 1));
  }
  pfs_dirs[dir_id]->items[itemscount] = item;
  pfs_dirs[dir_id]->itemscount++;
  return itemscount;
}

int pfs_dir_remove_item(int dir_id, int item_id, unsigned char d_type) {
  if (dir_id < 0 || dir_id >= pfs_max_items || pfs_dirs[dir_id] == NULL)
    return -1;

  pfs_dir_t *dir = pfs_dirs[dir_id];
  ESP_LOGD(TAG, "Folder '%s' (#%d) claims %d items (looking for #%d, type=%d)", dir->name, dir_id, dir->itemscount, item_id, d_type);

  for (int i = 0; i < dir->itemscount; i++) {
    if (dir->items[i] != NULL) {
      if (dir->items[i]->d_ino == item_id &&
          dir->items[i]->d_type == d_type) {
        ESP_LOGD(TAG, "Removing item '%s' (#%d)", dir->items[i]->d_name, item_id);
        free(dir->items[i]);
        dir->items[i] = NULL;

        // Shift remaining pointers down safely without reading out of bounds
        for (int j = i; j < dir->itemscount - 1; j++) {
          dir->items[j] = dir->items[j + 1];
        }
        dir->items[dir->itemscount - 1] = NULL;
        dir->itemscount--;

        if (dir->pos > i) {
          dir->pos--;
        }
        if (dir->itemscount == 0) {
          free(dir->items);
          dir->items = NULL;
        }
        break;
      }
    }
  }
  return dir->itemscount;
}

int pfs_dir_free_items(int dir_id) {
  int res = 0;
  if (pfs_dirs == NULL)
    return 0; // obviously already free
  if (pfs_dirs[dir_id] == NULL)
    return -1;
  if (pfs_dirs[dir_id]->items == NULL)
    return res; // unpopulated
  if (pfs_dirs[dir_id]->itemscount == 0)
    return res; // nothing to free
  for (int i = 0; i < pfs_dirs[dir_id]->itemscount; i++) {
    if (pfs_dirs[dir_id]->items[i] != NULL) {
      free(pfs_dirs[dir_id]->items[i]);
      pfs_dirs[dir_id]->items[i] = NULL;
      res++;
    }
  }

  free(pfs_dirs[dir_id]->items);
  pfs_dirs[dir_id]->items = NULL;
  return res;
}

int pfs_mkdir(const char *path) {
  int dir_id = pfs_find_dir(path);
  if (dir_id > -1) {
    return dir_id;
  }

  int dirslot = pfs_next_dir_avail();
  size_t pathlen = strlen(path);
  pfs_dirs[dirslot]->name = (char *)pfs_calloc(1, pathlen + 1);

  if (pfs_dirs[dirslot] == NULL || pfs_dirs[dirslot]->name == NULL) {
    ESP_LOGE(TAG, "Failed to create dir %s", path);
    return -1;
  }

  pfs_dirs[dirslot]->dir_id = dirslot;
  memcpy(pfs_dirs[dirslot]->name, path, pathlen + 1);
  pfs_dirs[dirslot]->name[pathlen] = '\0';
  pfs_dirs[dirslot]->itemscount = 0;
  if (dirslot == 0) { // root dir
    pfs_dirs[dirslot]->parent_dir = NULL;
    ESP_LOGD(TAG, "Created ROOTDir %s (len=%d, slot=%d)", path, strlen(path),
             dirslot);
    return 0;
  }

  char *parent_dir_name = pfs_dirname(strdupa(path));
  dir_id = 0;

  if (strlen(parent_dir_name) == 1 && parent_dir_name[0] == '/') {
    ESP_LOGD(TAG, "Assigning %s to root dir", path);
    pfs_dirs[dirslot]->parent_dir = pfs_dirs[0]; // attached to root dir
  } else {
    dir_id = pfs_find_dir(parent_dir_name);
    if (dir_id > -1) {
      ESP_LOGD(TAG, "Assigning %s to %s dir (#%d)", path, parent_dir_name,
               dir_id);
      pfs_dirs[dirslot]->parent_dir = pfs_dirs[dir_id];
    } else {
      ESP_LOGE(TAG,
               "Unreachable parent_dir for %s, directory creation cancelled",
               parent_dir_name);
      free(pfs_dirs[dirslot]->name);
      pfs_dirs[dirslot]->name = NULL;
      return -1;
    }
  }

  struct dirent *item = pfs_calloc(1, sizeof(struct dirent));
  if (item == NULL) {
    ESP_LOGE(TAG, "Can't alloc %d byte for directory entity",
             sizeof(struct dirent));
    return -1;
  }
  item->d_ino = dirslot;

  snprintf(item->d_name, 256, "%s", pfs_basename((char *)path));

  item->d_type = DT_DIR;
  pfs_dir_add_item(dir_id, item);

  ESP_LOGD(TAG, "Created dir %s (len=%d, slot=%d)", path, strlen(path),
           dirslot);
  return dirslot;
}

int pfs_rmdir(const char *path) {
  int dir_id = pfs_find_dir(path);
  if (dir_id < 0) {
    // directory does not exists, no need to delete
    ESP_LOGE(TAG, "Can't delete unexisting dir %s", path);
    return -1;
  }
  if (pfs_dirs[dir_id]->itemscount > 0) {
    ESP_LOGE(TAG, "Directory %s is not empty (%d item(s) remaining)", path, pfs_dirs[dir_id]->itemscount);
    return -1;
  }
  if (path[0] == '/' && path[1] == '\0') {
    ESP_LOGE(TAG, "Cowardly refusing to delete root dir");
    return -1;
  }

  pfs_dir_remove_item(pfs_dirs[dir_id]->parent_dir->dir_id, dir_id, DT_DIR);
  pfs_dir_free_items(dir_id);

  free(pfs_dirs[dir_id]->name);
  pfs_dirs[dir_id]->name = NULL;
  ESP_LOGD(TAG, "Deleted dir %s", path);
  return 0;
}

struct dirent *pfs_readdir(pfs_dir_t *dir) {
  if (dir->itemscount == 0) {
    ESP_LOGV(TAG, "Directory is empty");
    return NULL;
  }
  if (dir->pos < dir->itemscount) {
    int dir_pos = dir->pos;
    dir->pos++;
    if (dir->items[dir_pos] == NULL)
      return NULL;
    ESP_LOGV(TAG, "Next dir item in '%s' (#%d / %d)", dir->name, dir->pos,
             dir->itemscount);
    return dir->items[dir_pos];
  }
  ESP_LOGV(TAG, "End of dir");
  return NULL;
}

void pfs_closedir(pfs_dir_t *dir) {
  dir->pos = 0;
  // ESP_LOGD(TAG, "Closed dir #%d %s", dir->dir_id );
  return;
}

void pfs_rewinddir(pfs_dir_t *dir) {
  // makes no sense (yet?) to support that
  dir->pos = 0;
  // ESP_LOGD(TAG, "Rewinded %s dir", dir->name);
  return;
}

int vfs_pfs_fopen(const char *path, int flags, int mode) {

  pfs_file_t *tmp = pfs_fopen(path, flags, mode);
  if (tmp != NULL) {
    return tmp->file_id;
  }
  return -1;
}

ssize_t vfs_pfs_read(int fd, void *dst, size_t size) {
  if (pfs_files[fd] == NULL)
    return 0;
  if ((0 > fd) || (fd >= pfs_max_items)) {
    ESP_LOGE(TAG, "Invalid file descriptor: %d", fd);
    return -1;
  }
  return pfs_fread(dst, size, 1, pfs_files[fd]);
}

ssize_t vfs_pfs_write(int fd, const void *data, size_t size) {
  if (pfs_files[fd] == NULL)
    return 0;
  if ((0 > fd) || (fd >= pfs_max_items)) {
    ESP_LOGE(TAG, "Invalid file descriptor: %d", fd);
    return -1;
  }
  return pfs_fwrite(data, size, 1, pfs_files[fd]);
}

int vfs_pfs_close(int fd) {
  if (pfs_files[fd] == NULL)
    return -1;
  if ((0 > fd) || (fd >= pfs_max_items)) {
    ESP_LOGE(TAG, "Invalid file descriptor: %d", fd);
    return -1;
  }
  pfs_fclose(pfs_files[fd]);
  return 0;
}

int vfs_pfs_fsync(int fd) {
  // not sure it's needed with ramdisk
  return fd;
}

int vfs_pfs_fstat(int fd, struct stat *st) {
  assert(st);
  if (pfs_files[fd] == NULL) {
    ESP_LOGE(TAG, "Invalid file descriptor (%d)", fd);
    return -1;
  }
  if ((0 > fd) || (fd >= pfs_max_items)) {
    ESP_LOGE(TAG, "Invalid file descriptor: %d", fd);
    return -1;
  }
  struct stat s;
  int res = pfs_stat(pfs_files[fd]->name, &s);
  if (res == 1)
    return -1;
  memset(st, 0, sizeof(*st));
  st->st_size = s.st_size;
  st->st_mode = s.st_mode; // S_IRWXU | S_IRWXG | S_IRWXO | S_IFREG;
  return res;
}

int vfs_pfs_stat(const char *path, struct stat *st) {
  int res = pfs_stat(path, st);
  if (res == 1)
    return -1;
  return 0;
}

off_t vfs_pfs_lseek(int fd, off_t offset, int mode) {
  if (pfs_files[fd] == NULL)
    return -1;
  if ((0 > fd) || (fd >= pfs_max_items)) {
    ESP_LOGE(TAG, "Invalid file descriptor: %d", fd);
    return -1;
  }
  if (pfs_fseek(pfs_files[fd], offset, mode) == 0)
    return offset;
  return -1;
}

int vfs_pfs_unlink(const char *path) {
  int res = pfs_unlink(path); // 0 = success, 1 = fail
  if (res == 1)
    return -1;
  return 0;
}

int vfs_pfs_rename(const char *src, const char *dst) {
  return pfs_rename(src, dst);
}

int vfs_pfs_rmdir(const char *name) { return pfs_rmdir(name); }

int vfs_pfs_mkdir(const char *name, mode_t mode) {
  int dir_id = pfs_mkdir(name);
  if (dir_id < 0)
    return -1;
  return 0;
}

DIR *vfs_pfs_opendir(const char *name) {
  int file_id = pfs_find_file(name);
  if (file_id > -1) {
    ESP_LOGW(TAG, "Can't opendir(%s): a file exists with that name", name);
    return NULL;
  }

  int dir_id = pfs_find_dir(name);
  if (dir_id < 0) {
    ESP_LOGD(TAG, "Can't open dir %s", name);
    return NULL;
  }

  vfs_pfs_dir_handle_t *handle =
      (vfs_pfs_dir_handle_t *)pfs_calloc(1, sizeof(vfs_pfs_dir_handle_t));
  if (handle == NULL) {
    ESP_LOGE(TAG, "OOM allocating dir handle for %s", name);
    return NULL;
  }

  handle->dir_id = dir_id;
  handle->pos = 0;
  ESP_LOGV(TAG, "Opened dir '%s' (#%d, %d items)", pfs_dirs[dir_id]->name,
           dir_id, pfs_dirs[dir_id]->itemscount);
  return (DIR *)handle;
}


struct dirent *vfs_pfs_readdir(DIR *pdir) {
  assert(pdir);
  vfs_pfs_dir_handle_t *handle = (vfs_pfs_dir_handle_t *)pdir;

  if (handle->dir_id < 0 || handle->dir_id >= pfs_max_items ||
      pfs_dirs[handle->dir_id] == NULL ||
      pfs_dirs[handle->dir_id]->name == NULL) {
    ESP_LOGE(TAG, "Invalid dir handle #%d", handle->dir_id);
    return NULL;
  }

  pfs_dir_t *dir = pfs_dirs[handle->dir_id];
  while (handle->pos < dir->itemscount) {
    struct dirent *item = dir->items[handle->pos++];
    if (item != NULL) {
      memcpy(&handle->current_entry, item, sizeof(struct dirent));
      return &handle->current_entry;
    }
  }
  return NULL;
}

int vfs_pfs_readdir_r(DIR *pdir, struct dirent *entry,
                      struct dirent **out_dirent) {
  struct dirent *res = vfs_pfs_readdir(pdir);
  if (res == NULL) {
    *out_dirent = NULL;
    return 0;
  }
  memcpy(entry, res, sizeof(struct dirent));
  *out_dirent = entry;
  return 0;
}

long vfs_pfs_telldir(DIR *pdir) {
  assert(pdir);
  vfs_pfs_dir_handle_t *handle = (vfs_pfs_dir_handle_t *)pdir;
  return handle->pos;
}

void vfs_pfs_seekdir(DIR *pdir, long offset) {
  assert(pdir);
  vfs_pfs_dir_handle_t *handle = (vfs_pfs_dir_handle_t *)pdir;
  handle->pos = (offset < 0) ? 0 : (int)offset;
}

int vfs_pfs_closedir(DIR *pdir) {
  assert(pdir);
  free(pdir);
  return 0;
}

size_t vfs_pfs_ftell(FILE *stream) { return pfs_ftell((pfs_file_t *)stream); }

esp_err_t esp_vfs_pfs_register(const esp_vfs_pfs_conf_t *conf) {
  assert(conf->base_path);
  assert(conf->partition_label);

  esp_vfs_t vfs_pfs = {
    .flags = ESP_VFS_FLAG_DEFAULT,
    .open = &vfs_pfs_fopen,
    .read = &vfs_pfs_read,
    .write = &vfs_pfs_write,
    .close = &vfs_pfs_close,
    .fsync = &vfs_pfs_fsync,
    //.ftell       = &vfs_pfs_ftell, // you wish
    .fstat = &vfs_pfs_fstat,
    .stat = &vfs_pfs_stat,
    .lseek = &vfs_pfs_lseek,
    .unlink = &vfs_pfs_unlink,
    .rename = &vfs_pfs_rename,
    .mkdir = &vfs_pfs_mkdir,
    .rmdir = &vfs_pfs_rmdir,
    .opendir = &vfs_pfs_opendir,
    .readdir = &vfs_pfs_readdir,
    .readdir_r = &vfs_pfs_readdir_r,
    .seekdir = &vfs_pfs_seekdir,
    .closedir = &vfs_pfs_closedir,
    .telldir = &vfs_pfs_telldir
  };

  esp_err_t err = esp_vfs_register(conf->base_path, &vfs_pfs, NULL);

  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to register PSramFS to \"%s\"", conf->base_path);
    return err;
  }

  pfs_init(conf->partition_label);

  ESP_LOGD(TAG, "Successfully registered PSramFS to \"%s\"", conf->base_path);

  return ESP_OK;
}

esp_err_t esp_vfs_pfs_format(const char *base_path) {
  ESP_LOGD(TAG, "Formatting \"%s\"", base_path);

  pfs_clean_files();

  return ESP_OK;
}

esp_err_t esp_vfs_pfs_unregister(const char *base_path) {
  assert(base_path);

  ESP_LOGD(TAG, "Unregistering \"%s\"", base_path);

  esp_err_t err = esp_vfs_unregister(base_path);

  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to unregister \"%s\" (err=%d)", base_path, err);
    return err;
  }

  pfs_free();

  return ESP_OK;
}

esp_err_t esp_vfs_pfs_info(const char *partition_label, size_t *total_bytes,
                           size_t *used_bytes) {
  // this makes no sense as there is no "real" partition
  if (pfs_partition_label == NULL || pfs_partition_label[0] == '\0') {
    return ESP_ERR_INVALID_STATE;
  }

  *total_bytes = pfs_used_bytes();
  *used_bytes = pfs_get_partition_size();
  return ESP_OK;
}
