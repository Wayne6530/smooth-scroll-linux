# KDE Plasma 平滑滚动设置

[English](README.md) | **简体中文**

这是一个独立的 KDE Plasma 6 系统设置模块，用于配置 Smooth Scroll 守护进程。
它不依赖 `extensions/kde`：不会安装 KWin 特效，也不需要 KWin 开发头文件。

模块包含两个标签页：

- **配置**：编辑带有注释元数据的守护进程配置文件
  （`/etc/smooth-scroll/smooth-scroll.toml`）。表单根据文件中的
  `@label-*`、`@type`、`@unit`、`@group`、`@enum`、`@depends-on` 和
  `@disabled-when` 注释生成。写入前会校验所有值，并保留注释、键顺序以及
  不可编辑的配置段。
- **服务**：显示 `smooth-scroll.service` 的状态，可以启动、停止、重启服务，
  并控制是否开机自动启动。

界面提供英文和简体中文。语言选择遵循 Plasma/KDE 的区域设置。

## 依赖

- KDE Plasma 6 / Qt 6.5 或更高版本
- KF6 CoreAddons、I18n、KCMUtils 和 WidgetsAddons 开发文件
- CMake 3.20 或更高版本、Extra CMake Modules（ECM）、C++17 编译器、
  gettext 的 `msgfmt` 和 `git`
- systemd、PolicyKit（`pkexec`）和 `sudo`
- 首次构建需要网络访问，因为 CMake 会下载 toml++

在 Debian/Ubuntu 上，开发包通常可以通过以下命令安装：

```bash
sudo apt install build-essential cmake extra-cmake-modules gettext git \
  qt6-base-dev libkf6coreaddons-dev libkf6i18n-dev \
  libkf6kcmutils-dev libkf6widgetsaddons-dev pkexec
```

## 快速安装

在 Debian/Ubuntu、Fedora、Arch 或 openSUSE 的 KDE Plasma 6
会话中，从仓库根目录运行：

```bash
./extensions/kde-setting/install.sh
```

请以普通桌面用户身份运行，不要使用 root。脚本会拒绝以 root
安装，确认当前会话是 KDE Plasma 6，识别发行版和包管理器，只安装
缺失的依赖，然后在 `build/kde-setting-install` 中配置、构建，
并通过 `sudo cmake --install` 安装到 `/usr`。

脚本支持 apt（Debian/Ubuntu）、dnf（Fedora/RHEL）、pacman（Arch）
和 zypper（openSUSE）。不支持的发行版会退出，并给出需要手动安装的依赖
列表。脚本不会添加第三方软件源，不会升级发行版，也不会安装、启动
或重启 `smooth-scroll` 守护进程；`sudo` 只用于安装软件包和最后安装
模块。

如需在不改动系统的情况下检查环境并查看将执行的命令：

```bash
./extensions/kde-setting/install.sh --dry-run
```

`--dry-run` 会执行桌面环境、发行版和依赖检查，打印将要运行的软件包
与构建命令，然后退出，不调用 `sudo`，也不改动系统。完整用法可通过
`--help` 查看。如果当前桌面不是 KDE Plasma 6（包括 Plasma 5），脚本
会向 stderr 说明检测结果，并以非 0 状态退出。

安装完成后，打开
**系统设置 → 鼠标和触摸板 → 鼠标滚轮**，或运行
`kcmshell6 kcm_smooth_scroll`。

## 构建与安装

```bash
cmake -S extensions/kde-setting -B build/kde-setting \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build/kde-setting --parallel
sudo cmake --install build/kde-setting
```

安装内容：

- `kcm_smooth_scroll.so`：安装到 Plasma 6 系统设置插件目录
- `smooth-scroll-config-helper`：安装到 KDE libexec 目录
- 简体中文翻译目录：安装到 KDE locale 目录

该辅助程序没有 setuid 位。只有当当前用户无法写入配置文件时，才会通过
`pkexec` 以 root 身份启动它。

打开 **系统设置 → 鼠标和触摸板 → 鼠标滚轮**（英文：**System Settings →
Mouse & Touchpad → Smooth Scroll**），或者运行：

```bash
kcmshell6 kcm_smooth_scroll
```

也可以在系统设置中搜索 “鼠标滚轮” 找到该模块。

## 配置标签页

![配置标签页：左侧是守护进程设置的折叠面板，右侧是包含速度和位移曲线的滚动报表](docs/images/config-tab-zh.png)

该标签页按守护进程配置中的分组排列：设备、滚动、制动、拖拽视图、自动滚动、
高级，随后是为每个 `[[profiles]]` 条目生成的区块。所有区块合并为一个可滚动
的折叠面板，初始只展开 **滚动**；点击标题，或让标题获得焦点后按空格/回车，
即可展开或折叠。配置文件中的 profile 在这里仅作编辑，守护进程不会自动切换
运行时 profile。当 profile 重复顶层键时，这些设置只在所属分组显示一次；配置方案
区块仍保留名称和仅属于该 profile 的键。如果字段的元数据包含 `@depends-on`
或 `@disabled-when`，在依赖条件满足前该字段会被禁用。对于有范围限制的数值
字段，界面会同时提供滑块和数值框；`@unit` 单位显示在控件旁边，字段说明可以
通过旁边的 `?` 按钮查看。

右侧的 **滚动报表** 会用当前编辑器的值模拟单次滚轮、慢速滚动、快速滚动和
连续多段滚动，显示总距离、时长以及默认值对比，并绘制速度-时间和位移-时间
曲线。当前值为实线，默认值为虚线。报表会立即跟随未应用的编辑、滑块、
**重新加载** 和 **恢复默认值** 更新；**默认** 始终指内置 TOML，而不是磁盘上
的当前文件。模拟只覆盖滚动路径，不包含拖拽视图、自动滚动和鼠标制动。在最小
窗口尺寸下报表会比较紧凑，可能需要滚动查看。

修改会先保存在本地，点击 **应用** 后才会写入。保存流程如下：

1. 校验表单中的每个值；
2. 写入临时文件，并请求 PolicyKit 以 root 身份运行辅助程序；
3. 校验 TOML，并要求辅助程序中存在 `@config_version`；
4. 将原文件保留为 `smooth-scroll.toml.bak`，然后原子替换配置文件。

如果配置文件尚不存在，模块会显示内置默认值，点击 **应用** 会创建该文件。
**恢复默认值** 只会修改表单内容，在点击应用之前不会写入文件。

守护进程只会在启动时读取一次配置。应用修改后，请打开 **服务** 标签页并点击
**重启**，使修改生效。

如果 PolicyKit 授权被拒绝或取消，界面会显示错误，表单会保留已修改的内容，
方便重试。

## 服务标签页

![服务标签页：单元状态、启动、停止和重启按钮、开机自启动选项以及服务日志](docs/images/service-tab-zh.png)

服务标签页会显示以下状态之一：

- **运行中**：`smooth-scroll.service` 处于活动状态
- **已停止**：单元存在，但没有运行
- **未安装**：找不到单元文件
- **权限被拒绝**：PolicyKit 或 systemd 拒绝了请求
- **未知**：无法查询 systemd 或系统 D-Bus

**启动**、**停止** 和 **重启** 会操作 `smooth-scroll.service`。
停止前会请求确认。**开机自动启动** 对应 systemd 的单元文件状态：启用会将单元
加入 `graphical.target`，禁用前会请求确认。文件状态为 `static` 或
`masked` 的单元无法从模块中启用或禁用。

状态每五秒刷新一次，点击 **刷新** 也会立即刷新。

配置说明下方的 **服务日志** 会显示最近的 80 条 journal 记录，每十秒刷新
一次。页面高度足够时显示，窗口过小时自动隐藏。若当前用户无法读取系统日志，
日志区会提示加入 `systemd-journal` 组并重新登录。

## 测试

```bash
cmake -S extensions/kde-setting -B build/kde-setting -DBUILD_TESTING=ON
ctest --test-dir build/kde-setting --output-on-failure
```

十个测试覆盖配置解析与编辑、折叠面板与实时报表、与网页配置器的模拟一致性、
图表与报表行为、辅助程序的校验与原子写入流程、服务状态映射以及 KCM 元数据。
测试不会启动或停止真实服务。

## 说明

- 所有可见字符串都使用 `smooth-scroll-settings` 翻译域。字段标签和描述来自
  配置文件中的 `@label-en`/`@label-zh` 和 `@desc-en`/`@desc-zh` 注释。
- 解析器会保留注释和未知键，但表单中只显示带有注释元数据的字段。
- 如果需要在没有 root 权限的情况下本地测试，可以让模块指向一个可写文件：
  ```bash
  SMOOTH_SCROLL_CONFIG=/tmp/smooth-scroll.toml \
  SMOOTH_SCROLL_CONFIG_WRITER=direct kcmshell6 kcm_smooth_scroll
  ```
  这样会绕过 PolicyKit，只应配合测试文件使用。
