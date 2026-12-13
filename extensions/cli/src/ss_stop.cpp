// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include <smooth_scroll/ipc_client.h>

#include <iostream>

int main()
{
  smooth_scroll::IpcClient client;
  if (!client.connect())
    return 1;

  return client.brake() ? 0 : 1;
}