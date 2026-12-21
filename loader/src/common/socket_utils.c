#include <stdlib.h>
#include <string.h>
#include <errno.h>

#include <unistd.h>
#include <sys/socket.h>
#include <sys/uio.h>

#include "logging.h"

#include "socket_utils.h"

ssize_t write_loop(int fd, const void *buf, size_t count) {
  size_t written = 0;
  while (written < count) {
    ssize_t ret = TEMP_FAILURE_RETRY(write(fd, (const char *)buf + written, count - written));
    if (ret == -1) {
      if (errno == EAGAIN) {
        usleep(1000);
        continue;
      }
      PLOGE("write");
      return -1;
    }
    if (ret == 0) return (ssize_t)written;
    written += (size_t)ret;
  }
  return (ssize_t)written;
}

ssize_t read_loop_offset(int fd, void *buf, size_t count, off_t offset) {
  size_t read_bytes = 0;
  while (read_bytes < count) {
    ssize_t ret;
    if (offset == 0) ret = TEMP_FAILURE_RETRY(read(fd, (char *)buf + read_bytes, count - read_bytes));
    else ret = TEMP_FAILURE_RETRY(pread(fd, (char *)buf + read_bytes, count - read_bytes, offset + (off_t)read_bytes));
    if (ret == -1) {
      if (errno == EAGAIN) {
        usleep(1000);
        continue;
      }
      PLOGE("read");
      return -1;
    }
    if (ret == 0) return (ssize_t)read_bytes;
    read_bytes += (size_t)ret;
  }
  return (ssize_t)read_bytes;
}

ssize_t read_loop(int fd, void *buf, size_t count) {
  return read_loop_offset(fd, buf, count, 0);
}

ssize_t write_fd(int fd, int sendfd) {
  char cmsgbuf[CMSG_SPACE(sizeof(int))];
  memset(cmsgbuf, 0, sizeof(cmsgbuf));
  char buf[1] = { 0 };

  struct iovec iov = {
    .iov_base = buf,
    .iov_len = 1
  };

  struct msghdr msg = {
    .msg_iov = &iov,
    .msg_iovlen = 1,
    .msg_control = cmsgbuf,
    .msg_controllen = sizeof(cmsgbuf)
  };

  struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg);
  cmsg->cmsg_len = CMSG_LEN(sizeof(int));
  cmsg->cmsg_level = SOL_SOCKET;
  cmsg->cmsg_type = SCM_RIGHTS;

  memcpy(CMSG_DATA(cmsg), &sendfd, sizeof(int));

  ssize_t ret = TEMP_FAILURE_RETRY(sendmsg(fd, &msg, MSG_NOSIGNAL));
  if (ret == -1) {
    PLOGE("sendmsg");
    return -1;
  }
  return ret;
}

int read_fd(int fd) {
  char cmsgbuf[CMSG_SPACE(sizeof(int))];
  memset(cmsgbuf, 0, sizeof(cmsgbuf));

  int cnt = 1;
  struct iovec iov = {
    .iov_base = &cnt,
    .iov_len = sizeof(cnt)
  };

  struct msghdr msg = {
    .msg_iov = &iov,
    .msg_iovlen = 1,
    .msg_control = cmsgbuf,
    .msg_controllen = sizeof(cmsgbuf)
  };

  ssize_t ret = TEMP_FAILURE_RETRY(recvmsg(fd, &msg, MSG_WAITALL));
  if (ret == -1) {
    PLOGE("recvmsg");
    return -1;
  }

  int sendfd = -1;
  for (struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg); cmsg != NULL; cmsg = CMSG_NXTHDR(&msg, cmsg)) {
    if (cmsg->cmsg_level != SOL_SOCKET || cmsg->cmsg_type != SCM_RIGHTS || cmsg->cmsg_len < CMSG_LEN(sizeof(int))) continue;
    memcpy(&sendfd, CMSG_DATA(cmsg), sizeof(int));
    break;
  }

  if (sendfd == -1) {
    LOGE("Failed to receive fd in read_fd: No valid fd found in control message");
    return -1;
  }

  return sendfd;
}

/* Single-syscall vectored write_string (NekoZygisk 1.1) */
ssize_t write_string(int fd, const char *str) {
  size_t str_len = strlen(str);
  struct iovec iov[2] = {
    { .iov_base = &str_len, .iov_len = sizeof(size_t) },
    { .iov_base = (void *)str, .iov_len = str_len }
  };
  int iovcnt = str_len > 0 ? 2 : 1;
  size_t total = sizeof(size_t) + str_len;

  ssize_t n = TEMP_FAILURE_RETRY(writev(fd, iov, iovcnt));
  if (n == (ssize_t)total) return (ssize_t)str_len;
  if (n < 0) {
    if (errno != EAGAIN) {
      PLOGE("writev");
      return -1;
    }
    n = 0;
  }

  /* Fallback for partial writev */
  size_t off = (size_t)n;
  if (off < sizeof(size_t)) {
    if (write_loop(fd, (const char *)&str_len + off, sizeof(size_t) - off) != (ssize_t)(sizeof(size_t) - off))
      return -1;
    if (str_len > 0 && write_loop(fd, str, str_len) != (ssize_t)str_len)
      return -1;
  } else {
    size_t str_off = off - sizeof(size_t);
    if (str_off < str_len && write_loop(fd, str + str_off, str_len - str_off) != (ssize_t)(str_len - str_off))
      return -1;
  }
  return (ssize_t)str_len;
}

char *read_string(int fd) {
  size_t str_len = 0;
  ssize_t read_bytes = read_loop(fd, &str_len, sizeof(size_t));
  if (read_bytes != (ssize_t)sizeof(size_t)) {
    LOGE("Failed to read string length: Not all bytes were read (%zd != %zu).\n", read_bytes, sizeof(size_t));
    return NULL;
  }

  char *buf = malloc(str_len + 1);
  if (buf == NULL) {
    PLOGE("allocate memory for string");
    return NULL;
  }

  if (str_len > 0) {
    read_bytes = read_loop(fd, buf, str_len);
    if (read_bytes != (ssize_t)str_len) {
      LOGE("Failed to read string: Promised bytes doesn't exist (%zd != %zu).\n", read_bytes, str_len);
      free(buf);
      return NULL;
    }
  }

  buf[str_len] = '\0';
  return buf;
}

#define write_func(type)                       \
  ssize_t write_## type(int fd, type val) {    \
    return write_loop(fd, &val, sizeof(type)); \
  }

#define read_func(type)                      \
  ssize_t read_## type(int fd, type *val) {  \
    return read_loop(fd, val, sizeof(type)); \
  }

write_func(uint8_t)
read_func(uint8_t)

write_func(uint32_t)
read_func(uint32_t)

write_func(size_t)
read_func(size_t)
