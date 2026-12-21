#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <inttypes.h>
#include <sys/mman.h>
#include <sys/sysmacros.h>
#include <sys/utsname.h>
#include <ctype.h>

#include "logging.h"
#include "misc.h"

int parse_int(const char *str) {
  if (!str || !*str) return -1;

  long val = 0;
  for (const unsigned char *c = (const unsigned char *)str; *c; c++) {
    if (*c < '0' || *c > '9') return -1;
    val = val * 10 + (*c - '0');
    if (val > INT_MAX) return -1;
  }

  return (int)val;
}

struct kernel_version parse_kversion() {
  struct utsname uts;
  if (uname(&uts) == -1) {
    PLOGE("uname");
    return (struct kernel_version) { 0 };
  }

  struct kernel_version version = { 0 };
  if (sscanf(uts.release, "%hhu.%u.%u", &version.major, &version.minor, &version.patch) != 3) {
    LOGE("Failed to parse kernel version");
    return (struct kernel_version) { 0 };
  }

  return version;
}

static inline bool parse_hex_uptr(const char **pp, uintptr_t *out) {
  const char *p = *pp;
  uintptr_t v = 0;
  size_t digits = 0;

  while (*p) {
    unsigned char c = (unsigned char)*p;
    uintptr_t d;
    if (c >= '0' && c <= '9') d = (uintptr_t)(c - '0');
    else if (c >= 'a' && c <= 'f') d = (uintptr_t)(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') d = (uintptr_t)(c - 'A' + 10);
    else break;
    v = (v << 4) | d;
    digits++;
    p++;
  }

  if (digits == 0) return false;
  *pp = p;
  *out = v;
  return true;
}

static inline bool parse_dec_u64(const char **pp, uint64_t *out) {
  const char *p = *pp;
  uint64_t v = 0;
  size_t digits = 0;

  while (*p >= '0' && *p <= '9') {
    v = v * 10 + (uint64_t)(*p - '0');
    digits++;
    p++;
  }

  if (digits == 0) return false;
  *pp = p;
  *out = v;
  return true;
}

/* Fast zero-sscanf /proc/<pid>/maps parser (NekoZygisk 1.1) */
struct maps_info *parse_maps(const char *pid) {
  char path[(sizeof("/proc//maps") - 1) + 16 + 1];
  snprintf(path, sizeof(path), "/proc/%s/maps", pid);

  FILE *fp = fopen(path, "r");
  if (!fp) {
    PLOGE("Failed to open %s", path);
    return NULL;
  }

  struct maps_info *info_array = calloc(1, sizeof(struct maps_info));
  if (!info_array) {
    PLOGE("allocate memory");
    fclose(fp);
    return NULL;
  }

  size_t infos_capacity = 256;
  info_array->maps = malloc(infos_capacity * sizeof(struct map_entry));
  if (!info_array->maps) {
    PLOGE("allocate memory for maps");
    free(info_array);
    fclose(fp);
    return NULL;
  }
  info_array->length = 0;

  char line[1024];
  while (fgets(line, sizeof(line), fp) != NULL) {
    size_t len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
      line[--len] = '\0';
    }

    const char *p = line;
    uintptr_t start = 0, end = 0, offset = 0, dev_maj = 0, dev_min = 0;
    uint64_t inode_u64 = 0;

    if (!parse_hex_uptr(&p, &start) || *p != '-') continue;
    p++;
    if (!parse_hex_uptr(&p, &end) || *p != ' ') continue;
    while (*p == ' ') p++;

    if (!p[0] || !p[1] || !p[2] || !p[3]) continue;
    int perms_bit = 0;
    if (p[0] == 'r') perms_bit |= PROT_READ;
    if (p[1] == 'w') perms_bit |= PROT_WRITE;
    if (p[2] == 'x') perms_bit |= PROT_EXEC;
    bool is_private = (p[3] == 'p');
    p += 4;
    if (*p != ' ') continue;
    while (*p == ' ') p++;

    if (!parse_hex_uptr(&p, &offset) || *p != ' ') continue;
    while (*p == ' ') p++;

    if (!parse_hex_uptr(&p, &dev_maj) || *p != ':') continue;
    p++;
    if (!parse_hex_uptr(&p, &dev_min) || *p != ' ') continue;
    while (*p == ' ') p++;

    if (!parse_dec_u64(&p, &inode_u64)) continue;
    while (*p == ' ' || *p == '\t') p++;

    char *path_str = strdup(p);
    if (!path_str) {
      PLOGE("allocate memory for map path");
      goto cleanup_maps;
    }

    if (info_array->length >= infos_capacity) {
      size_t next_cap = infos_capacity * 2;
      struct map_entry *tmp_maps = realloc(info_array->maps, next_cap * sizeof(struct map_entry));
      if (!tmp_maps) {
        PLOGE("reallocate (extend: %zu -> %zu) memory for maps", infos_capacity, next_cap);
        free(path_str);
        goto cleanup_maps;
      }
      info_array->maps = tmp_maps;
      infos_capacity = next_cap;
    }

    info_array->maps[info_array->length++] = (struct map_entry) {
      .start = start,
      .end = end,
      .perms = perms_bit,
      .is_private = is_private,
      .offset = offset,
      .dev = makedev((unsigned int)dev_maj, (unsigned int)dev_min),
      .inode = (ino_t)inode_u64,
      .path = path_str
    };
  }

  fclose(fp);

  if (info_array->length == 0) {
    LOGE("Failed to find any maps in %s", pid);
    free(info_array->maps);
    free(info_array);
    return NULL;
  }

  struct map_entry *tmp_maps = realloc(info_array->maps, info_array->length * sizeof(struct map_entry));
  if (tmp_maps) info_array->maps = tmp_maps;

  return info_array;

cleanup_maps:
  for (size_t i = 0; i < info_array->length; i++) {
    free(info_array->maps[i].path);
  }
  free(info_array->maps);
  free(info_array);
  fclose(fp);
  return NULL;
}

void free_maps(struct maps_info *maps) {
  if (!maps) return;
  for (size_t i = 0; i < maps->length; i++) {
    free(maps->maps[i].path);
  }
  free(maps->maps);
  free(maps);
}
