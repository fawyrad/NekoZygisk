#include "daemon.h"
#include "logging.h"
#include "misc.h"

#include <sys/stat.h>

#include "hook.h"
#include "neko_obf.h"
#include "ptrace_clear.h"

__attribute__((visibility("default")))
void entry(void *addr, size_t size, int tango_flag, int clear_ptrace_msg) {
  LOGD("NekoZygisk%s library injected, version %s", tango_flag ? " [TANGO]" : "", ZKSU_VERSION);

  start_addr = addr;
  block_size = size;

  struct stat self_stat;
  char self_path[64];
#ifdef __LP64__
  NEKO_DEOBF(self_path, OBF_SELF_LIB64);
#else
  NEKO_DEOBF(self_path, OBF_SELF_LIB32);
#endif
  int st_ret = stat(self_path, &self_stat);
  neko_wipe_buf(self_path, sizeof(self_path));
  if (st_ret != 0) {
    PLOGE("Failed to stat self library");

    return;
  }

  self_dev = self_stat.st_dev;
  self_ino = self_stat.st_ino;

  LOGD("start plt hooking");
  hook_functions();

  if (clear_ptrace_msg) {
    LOGD("Stale ptrace_message detected, sending seccomp event");

    perform_ptrace_message_clear();
  }

  if (!rezygiskd_zygote_injected()) {
    LOGE("NekoZygiskd is not running");

    return;
  }

  LOGD("Zygisk library execution done, addr: %p, size: %zu", addr, size);
}
