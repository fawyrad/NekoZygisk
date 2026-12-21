#include <stdio.h>
#include <string.h>
#include <errno.h>

#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/system_properties.h>

#include "../utils.h"
#include "common.h"

#include "kernelsu.h"

const char *ksu_manager_pkgs[] = {
  "me.weishu.kernelsu",
  "me.weishu.kernelsu.debug",
  "com.rifsxd.ksunext",
  "com.rifsxd.ksunext.debug",
  "com.shirkneko.sukisu",
  "com.shirkneko.sukisu.debug",
  "com.shirkneko.sukisu.ultra",
  "com.sukisu.ultra",
  "com.sukisu.ultra.debug",
  "com.sukisu.nova",
  "com.resukisu.resukisu",
  "me.sukisu.ultra",
  "me.sukisu.nova",
  "com.kernelsu.rksu",
  "me.garfieldhan.holmes",
  "me.yuki.fina",
  "me.bmax.apatch",
};

/* INFO: It would be presumed it is a unsigned int,
           so we need to cast it to signed int to
           avoid any potential UB.
*/
#define KSU_INSTALL_MAGIC1 (int)0xDEADBEEF
#define KSU_INSTALL_MAGIC2 (int)0xCAFEBABE

#define CMD_GET_VERSION 2
#define CMD_UID_GRANTED_ROOT 12
#define CMD_UID_SHOULD_UMOUNT 13
#define CMD_GET_MANAGER_UID 16
#define CMD_HOOK_MODE 0xC0DEAD1A

struct ksu_uid_granted_root_cmd {
  uint32_t uid;
  uint8_t granted;
};

struct ksu_uid_should_umount_cmd {
  uint32_t uid;
  uint8_t should_umount;
};

struct ksu_get_manager_uid_cmd {
  uint32_t uid;
};

struct ksu_set_feature_cmd {
  uint32_t feature_id;
  uint64_t value;
};

struct ksu_get_hook_mode_cmd {
  char mode[16];
};

#define KSU_IOCTL_UID_GRANTED_ROOT _IOC(_IOC_READ|_IOC_WRITE, 'K', 8, 0)
#define KSU_IOCTL_UID_SHOULD_UMOUNT _IOC(_IOC_READ|_IOC_WRITE, 'K', 9, 0)
#define KSU_IOCTL_GET_MANAGER_UID _IOC(_IOC_READ, 'K', 10, 0)
#define KSU_IOCTL_SET_FEATURE _IOC(_IOC_WRITE, 'K', 14, 0)

/* INFO: KernelSU-Next specific */
#define KSU_IOCTL_GET_HOOK_MODE _IOC(_IOC_READ, 'K', 98, 0)

static enum kernelsu_variants variant = KOfficial;

static int ksu_fd = -1;

static bool supports_manager_uid_retrieval = false;
static bool ksu_uses_new_ksuctl = false;

void ksu_get_existence(struct root_impl_state *state) {
  char platform[PROP_VALUE_MAX];
  get_property("ro.board.platform", platform);

  /* INFO: On Waydroid, the SYS_reboot call will trigger a SIGSYS signal, resulting
             in the crash of ReZygiskd. To avoid that, read the platform property
             and not try to call KernelSU v3 interface, jumping to KernelSU v1
             interface which doesn't require the SYS_reboot call. */
  if (strcmp(platform, "waydroid") == 0)
    goto try_prctl;

  syscall(SYS_reboot, KSU_INSTALL_MAGIC1, KSU_INSTALL_MAGIC2, 0, (void *)&ksu_fd);
  if (ksu_fd == -1) {
    try_prctl:

    /* INFO: Perhaps it uses the old ksuctl interface */
    int reply_ok = 0;

    int version = 0;
    prctl(KSU_INSTALL_MAGIC1, CMD_GET_VERSION, &version, 0, &reply_ok);

    if (version == 0) state->state = Abnormal;
    else if (version >= MIN_KSU_VERSION) {
      /* INFO: Some custom kernels for custom ROMs have pre-installed KernelSU.
              Some users don't want to use KernelSU, but, for example, Magisk.
              This if allows this to happen, as it checks if "ksud" exists,
              which in case it doesn't, it won't be considered as supported. */
      if (access("/data/adb/ksu/bin/ksud", F_OK) == -1) {
        LOGW("KernelSU %d detected, but ksud not found.", version);

        state->state = Inexistent;

        return;
      }

      state->state = Supported;

      char mode[16] = { 0 };
      prctl(KSU_INSTALL_MAGIC1, CMD_HOOK_MODE, mode, NULL, &reply_ok);

      if (mode[0] != '\0') state->variant = KNext;
      else state->variant = KOfficial;

      variant = state->variant;

      /* INFO: CMD_GET_MANAGER_UID is a KernelSU Next feature, however we won't
                limit to KernelSU Next only in case other forks wish to implement
                it. */
      prctl(KSU_INSTALL_MAGIC1, CMD_GET_MANAGER_UID, NULL, NULL, &reply_ok);

      if (reply_ok == KSU_INSTALL_MAGIC1) {
        LOGI("KernelSU implementation supports CMD_GET_MANAGER_UID.\n");

        supports_manager_uid_retrieval = true;
      }
    }
    else if (version >= 1 && version <= MIN_KSU_VERSION - 1) state->state = TooOld;
    else state->state = Abnormal;

    return;
  }

  if (access("/data/adb/ksu/bin/ksud", F_OK) == -1) {
    LOGW("KernelSU (ioctl) detected, but ksud not found.");

    state->state = Inexistent;

    return;
  }

  ksu_uses_new_ksuctl = true;

  bool keep_ksu_umount = false;
  FILE *mcfg = fopen("/data/adb/nekozygisk/neko.conf", "r");
  if (mcfg) {
    char line[128];
    while (fgets(line, sizeof(line), mcfg)) {
      if (strncmp(line, "KEEP_KSU_UMOUNT=1", 17) == 0) {
        keep_ksu_umount = true;
        break;
      }
    }
    fclose(mcfg);
  }

  if (!keep_ksu_umount) {
    struct ksu_set_feature_cmd cmd = {
      .feature_id = 1, /* INFO: kernel_umount */
      .value = 0
    };

    /* INFO: Tell KernelSU to not umount, and let us handle it */
    if (ioctl(ksu_fd, KSU_IOCTL_SET_FEATURE, &cmd) == -1) {
      LOGW("Failed to ioctl KSU_IOCTL_SET_FEATURE: %s\n", strerror(errno));

      /* INFO: Not a fatal error, just log and continue */
    }
  } else {
    LOGI("NekoWheel: keeping KernelSU/SUSFS native kernel_umount enabled\n");
  }

  struct ksu_get_hook_mode_cmd hook_mode_cmd = { 0 };
  ioctl(ksu_fd, KSU_IOCTL_GET_HOOK_MODE, &hook_mode_cmd);

  if (hook_mode_cmd.mode[0] != '\0') state->variant = KNext;
  else state->variant = KOfficial;

  state->state = Supported;
}

bool ksu_uid_granted_root(uid_t uid) {
  if (!ksu_uses_new_ksuctl) {
    bool granted = false;
    uint32_t result = 0;
    prctl(KSU_INSTALL_MAGIC1, CMD_UID_GRANTED_ROOT, uid, &granted, &result);

    if ((int)result != KSU_INSTALL_MAGIC1) return false;

    return granted;
  }

  struct ksu_uid_granted_root_cmd cmd = {
    .uid = uid,
    .granted = 0
  };

  if (ioctl(ksu_fd, KSU_IOCTL_UID_GRANTED_ROOT, &cmd) == -1) {
    LOGE("Failed to ioctl KSU_IOCTL_UID_GRANTED_ROOT: %s\n", strerror(errno));

    return false;
  }

  return cmd.granted;
}

bool ksu_uid_should_umount(uid_t uid) {
  if (!ksu_uses_new_ksuctl) {
    bool should_umount = false;
    uint32_t result = 0;
    prctl(KSU_INSTALL_MAGIC1, CMD_UID_SHOULD_UMOUNT, uid, &should_umount, &result);

    if ((int)result != KSU_INSTALL_MAGIC1) return false;

    return should_umount;
  }

  struct ksu_uid_should_umount_cmd cmd = {
    .uid = uid,
    .should_umount = 0
  };

  if (ioctl(ksu_fd, KSU_IOCTL_UID_SHOULD_UMOUNT, &cmd) == -1) {
    LOGE("Failed to ioctl KSU_IOCTL_UID_SHOULD_UMOUNT: %s\n", strerror(errno));

    return false;
  }

  return cmd.should_umount;
}

static uid_t cached_mgr_uids[32];
static size_t cached_mgr_uids_len = 0;
static bool cached_mgr_uids_ready = false;

static void ksu_cache_known_managers_once(void) {
  if (cached_mgr_uids_ready) return;
  cached_mgr_uids_ready = true;
  size_t count = sizeof(ksu_manager_pkgs) / sizeof(ksu_manager_pkgs[0]);
  for (size_t i = 0; i < count && cached_mgr_uids_len < 32; i++) {
    uid_t m_uid = uid_from_pkg(ksu_manager_pkgs[i]);
    if (m_uid) cached_mgr_uids[cached_mgr_uids_len++] = APP_ID(m_uid);
  }
}

static bool ksu_uid_matches_known_manager(uid_t uid) {
  ksu_cache_known_managers_once();
  uid_t app_id = APP_ID(uid);
  for (size_t i = 0; i < cached_mgr_uids_len; i++) {
    if (app_id == cached_mgr_uids[i]) return true;
  }
  return false;
}

bool ksu_uid_is_manager(uid_t uid) {
  if (!ksu_uses_new_ksuctl) {
    if (supports_manager_uid_retrieval) {
      int reply_ok = 0;

      uid_t manager_uid = 0;
      prctl(KSU_INSTALL_MAGIC1, CMD_GET_MANAGER_UID, &manager_uid, NULL, &reply_ok);

      if (manager_uid && APP_ID(uid) == APP_ID(manager_uid)) return true;
    }

    return ksu_uid_matches_known_manager(uid);
  }

  /* INFO: If it uses ioctl, check kernel manager UID first, then fall back to known manager packages
           so SukiSU-Ultra / SukiSU-Nova / ReSukiSU always receive ZYGISK_ENABLED=1. */
  struct ksu_get_manager_uid_cmd cmd = { 0 };
  if (ioctl(ksu_fd, KSU_IOCTL_GET_MANAGER_UID, &cmd) != -1) {
    if (cmd.uid && APP_ID(uid) == APP_ID(cmd.uid)) return true;
  } else {
    LOGW("Failed to ioctl KSU_IOCTL_GET_MANAGER_UID: %s", strerror(errno));
  }

  return ksu_uid_matches_known_manager(uid);
}

void ksu_cleanup(void) {
  if (ksu_fd != -1) {
    close(ksu_fd);
    ksu_fd = -1;
  }
}
