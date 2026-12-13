// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <smooth_scroll/ipc_protocol.h>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace smooth_scroll
{

inline SmoothScrollIPC* connect_ipc()
{
  int fd = shm_open(IPC_SHM_NAME, O_RDWR | O_CLOEXEC, 0666);
  if (fd == -1)
  {
    return nullptr;
  }

  // A truncated or planted segment must not be mapped: reading past the end of the backing
  // file would raise SIGBUS instead of reporting that no daemon is running.
  struct stat info {};
  if (fstat(fd, &info) != 0 || info.st_size < static_cast<off_t>(sizeof(SmoothScrollIPC)))
  {
    close(fd);
    return nullptr;
  }

  void* addr = mmap(nullptr, sizeof(SmoothScrollIPC), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  close(fd);

  if (addr == MAP_FAILED)
  {
    return nullptr;
  }

  auto* ipc = static_cast<SmoothScrollIPC*>(addr);

  if (ipc->magic_version.load(std::memory_order_relaxed) != IPC_MAGIC_VERSION_EXPECTED)
  {
    munmap(ipc, sizeof(SmoothScrollIPC));
    return nullptr;
  }

  return ipc;
}

}  // namespace smooth_scroll
