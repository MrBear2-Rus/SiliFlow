#pragma once

// =============================================================================
//  SiliFlow · app/Preferences.h
//  偏好的落盘（wxConfig）。放在 app/ 是因为它属于「程序外壳」职责：
//  core/AppSettings 只描述有哪些字段，不知道存在哪里。
//
//  存储位置：wxConfig 的默认位置（Windows 注册表 HKCU\Software\<vendor>\<app>）。
//  vendor / app 名在 cMain.cpp 的 SetAppName / SetVendorName 里设定。
// =============================================================================

#include "core/AppSettings.h"

namespace sf
{

/// 读取偏好。文件 / 注册表里没有值时返回默认值；非法值会被 Sanitize 钳住。
AppSettings LoadAppSettings();

/// 写入偏好。失败返回 false（例如没有写权限），调用方决定要不要提示。
bool SaveAppSettings(const AppSettings& settings);

}  // namespace sf
