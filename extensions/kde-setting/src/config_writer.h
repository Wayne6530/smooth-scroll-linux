// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <QString>

namespace SmoothScrollSettings
{

QString configFilePath();
QString configHelperPath();
bool writeConfigFile(const QString& path, const QString& content, QString* error);
bool saveConfigWithPrivileges(const QString& path, const QString& content, QString* error);

}  // namespace SmoothScrollSettings
