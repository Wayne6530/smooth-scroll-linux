/**
 * Simple i18n module. Language is stored in localStorage.
 * Labels and descriptions come from the static param schema.
 */
// eslint-disable-next-line no-unused-vars
const I18n = (() => {
  let currentLang = localStorage.getItem('lang') || 'en';

  function lang() {
    return currentLang;
  }

  function setLang(lang) {
    currentLang = lang;
    localStorage.setItem('lang', lang);
  }

  function label(param) {
    return currentLang === 'zh' ? (param['label-zh'] || param['label-en'] || param.key) : (param['label-en'] || param.key);
  }

  function desc(param) {
    return currentLang === 'zh' ? (param['desc-zh'] || param['desc-en'] || '') : (param['desc-en'] || '');
  }

  function t(key) {
    const translations = {
      'app.title': { en: 'Smooth Scroll Configurator', zh: 'Smooth Scroll 配置器' },
      'btn.download': { en: 'Download config', zh: '下载配置' },
      'btn.reset': { en: 'Reset to Defaults', zh: '恢复默认值' },
      'btn.close': { en: 'Close', zh: '关闭' },
      'btn.preview-export': { en: 'Preview & export', zh: '预览与导出' },
      'toml.preview': { en: 'TOML Preview', zh: 'TOML 预览' },
      'validation.direct-binding': { en: 'The direct mode toggle key conflicts with this profile binding', zh: '直连模式切换键与此配置中的按键绑定冲突' },
      'group.device': { en: 'Device', zh: '设备' },
      'group.scroll': { en: 'Scroll', zh: '滚动' },
      'group.braking': { en: 'Braking', zh: '制动' },
      'group.drag-view': { en: 'Drag View', zh: '拖拽视图' },
      'group.auto-scroll': { en: 'Auto Scroll', zh: '自动滚动' },
      'group.advanced': { en: 'Advanced', zh: '高级' },
      'scenario.title': { en: 'Simulation Scenario', zh: '模拟场景' },
      'scenario.single': { en: 'Single Tick', zh: '单次滚动' },
      'scenario.slow': { en: 'Slow Scroll', zh: '慢速滚动' },
      'scenario.fast': { en: 'Fast Scroll', zh: '快速滚动' },
      'scenario.multi-burst': { en: 'Multi-Burst', zh: '多组快速' },
      'summary.distance': { en: 'Total Distance', zh: '总距离' },
      'summary.duration': { en: 'Duration', zh: '持续时间' },
      'summary.default': { en: 'default', zh: '默认' },
      'summary.current': { en: 'current', zh: '当前' },
      'chart.speed': { en: 'Speed vs Time', zh: '速度-时间曲线' },
      'chart.displacement': { en: 'Displacement vs Time', zh: '位移-时间曲线' },
      'chart.legend.default': { en: 'Default', zh: '默认' },
      'chart.legend.default-speed': { en: 'Default speed', zh: '默认速度模式' },
      'chart.legend.default-distance': { en: 'Default distance', zh: '默认距离模式' },
      'chart.legend.default-hybrid': { en: 'Default hybrid', zh: '默认混合模式' },
      'chart.legend.current': { en: 'Current', zh: '当前' },
      'unit.ms': { en: 'ms', zh: 'ms' },
      'scroll.effect': { en: 'Wheel Effect', zh: '滚轮效果' },
      'scroll.smooth': { en: 'Smooth scrolling', zh: '平滑滚动' },
      'scroll.instant': { en: 'Instant scrolling', zh: '即时滚动' },
      'scroll.smooth-description': { en: 'Tune the smoothing model and inertia below.', zh: '在下方调整平滑模型和惯性效果。' },
      'scroll.instant-description': { en: 'Each wheel event immediately emits the selected distance, without inertia. Smoothing parameters are calculated automatically. Switch to smooth scrolling to edit them. Auto Scroll and Drag View remain independently configurable.', zh: '每次滚轮输入立即输出指定距离，不产生惯性。平滑参数由系统自动计算，切换到平滑滚动后可手动调整。Auto Scroll 和 Drag View 仍可独立配置。' },
      'scroll.preset-disabled': { en: 'Calculated automatically or unused in instant scrolling mode. Switch to smooth scrolling to edit.', zh: '此项在即时滚动模式下自动计算或不生效。切换到平滑滚动后可调整。' },
      'scroll.always': { en: 'Always — instant scrolling has no ongoing inertia.', zh: '始终可用：即时滚动没有持续惯性。' },
      'scroll.instant-tip': { en: 'Adjust Wheel Tick Distance to change each immediate step. There is no inertial tail.', zh: '调节“单次滚轮距离”改变每次立即输出的距离，不会产生惯性尾部。' },
      'validation.native-distance': { en: 'Single-tick distance differs from the native 120-unit wheel tick.', zh: '单次滚动距离不等于原生 120 单位滚轮距离。' },
      'validation.configured-distance': { en: 'Single-tick distance differs from the configured Wheel Tick Distance.', zh: '单次滚动距离不等于配置的单次滚轮距离。' },
      'validation.fix-before-preview': { en: 'Fix these settings before previewing', zh: '请先修正以下配置' },
      'simulation.invalid': { en: 'Fix the current profile’s settings to update its simulation.', zh: '请修正当前 Profile 的配置以更新仿真。' },
      'validation.order': { en: 'Minimum must not exceed maximum', zh: '最小值不能大于最大值' },
      'validation.buttons': { en: 'Enabled special functions must use different buttons', zh: '启用的特殊功能必须使用不同按键' },
      'validation.value': { en: 'Enter a valid value', zh: '请填写有效值' },
      'validation.device-settings': { en: 'Device settings', zh: '设备设置' },
      'validation.device': { en: 'Allow mode requires at least one rule. Enter a name, a pair of 16-bit hexadecimal IDs, or both.', zh: '允许模式至少需要一条规则。填写名称或一对 16 位十六进制 ID，也可以同时填写。' },
      'validation.offset': { en: 'Auto Scroll speed and deadzone produce an offset beyond the supported range', zh: 'Auto Scroll 速度与死区组合超出支持的偏移范围' },
      'nav.feature': { en: 'Feature', zh: '功能' },
      'nav.quickstart': { en: 'Quick Start', zh: '快速上手' },
      'nav.config': { en: 'Customization', zh: '自定义' },
      'nav.faq': { en: 'FAQ', zh: 'FAQ' },
      'version.config': { en: 'Config Version', zh: '配置版本' },
      'key.add': { en: '+ Add key', zh: '+ 添加按键' },
      'key.code-placeholder': { en: 'code', zh: '键码' },
      'device.remove': { en: 'Remove rule', zh: '删除规则' },
      'device.authorize': { en: 'Choose a device…', zh: '选择设备…' },
      'device.hid-empty': { en: 'Choose a device to grant browser access, then use + to add its ID pair.', zh: '首次使用时，先选择设备并授权，再点 + 添加它的 ID 对。' },
      'device.terminal': { en: 'Linux input devices', zh: 'Linux 输入设备' },
      'device.manual': { en: 'Enter device details', zh: '手动填写' },
      'device.vendorId': { en: 'Vendor ID (hex)', zh: '厂商 ID（十六进制）' },
      'device.productId': { en: 'Product ID (hex)', zh: '产品 ID（十六进制）' },
      'device.command-help': { en: 'Run this command on the Linux computer where Smooth Scroll runs.', zh: '在运行 Smooth Scroll 的 Linux 电脑上执行这条命令。' },
      'device.browser': { en: 'Devices shared with this browser', zh: '已授权浏览器访问的设备' },
      'device.vendor-placeholder': { en: 'Vendor ID', zh: '厂商 ID' },
      'device.product-placeholder': { en: 'Product ID', zh: '产品 ID' },
      'device.name-placeholder': { en: 'Linux input device name', zh: 'Linux 输入设备名称' },
      'device.import-output': { en: 'Import device list', zh: '导入设备列表' },
      'device.import': { en: 'Show available rules', zh: '查看可选规则' },
      'device.cancel': { en: 'Cancel', zh: '取消' },
      'device.no-candidates': { en: 'No device rules found in this output.', zh: '这段输出中没有可选的设备规则。' },
      'device.output': { en: 'Paste the full command output', zh: '粘贴完整的命令输出' },
      'device.add-rule': { en: 'Add', zh: '添加' },
      'device.ids-badge': { en: 'Vendor ID / Product ID', zh: '厂商 ID / 产品 ID' },
      'device.merge': { en: 'Remove redundant rules', zh: '移除冗余规则' },
      'device.rule-count': { en: '{total} total · {redundant} redundant', zh: '共 {total} 条 · 冗余 {redundant} 条' },
      'device.invalid-lines': { en: 'Unrecognized lines', zh: '无法识别的行号' },
      'device.invalid-rule': { en: 'Enter a name or both IDs. Each ID must have 1–4 hexadecimal digits.', zh: '请填写名称或完整的 ID 对，每个 ID 为 1 至 4 位十六进制数。' },
      'device.confirm': { en: 'Add rule', zh: '添加规则' },
      'device.find-name': { en: 'Add device rules', zh: '添加设备规则' },
      'device.name': { en: 'Exact Linux input name', zh: 'Linux 输入节点完整名称' },
      'device.webhid-unsupported': { en: 'WebHID requires a supported Chromium browser.', zh: 'WebHID 需要受支持的 Chromium 浏览器。' },
      'device.selection-failed': { en: 'Could not read the selected device.', zh: '无法读取所选设备。' },
      'device.unnamed': { en: 'Unnamed HID device', zh: '未命名 HID 设备' },
      'device.role-mouse': { en: 'Mouse', zh: '鼠标' },
      'device.role-keyboard': { en: 'Keyboard', zh: '键盘' },
      'device.role-composite': { en: 'Mouse + Keyboard', zh: '鼠标 + 键盘' },
      'device.role-hid': { en: 'HID', zh: 'HID' },
      'summary.truncated': { en: 'Simulation exceeded max time. Actual duration/distance may be longer.', zh: '模拟超过最大时间。实际持续时间/距离可能更长。' },
      'tips.label': { en: 'Tips:', zh: '提示：' },
      'next-steps.title': { en: 'Next Steps', zh: '后续步骤' },
      'next-steps.step1': { en: 'Download the .toml configuration file.', zh: '下载 .toml 配置文件。' },
      'next-steps.step2': { en: 'Edit or replace the config file at /etc/smooth-scroll/smooth-scroll.toml', zh: '编辑或替换配置文件 /etc/smooth-scroll/smooth-scroll.toml' },
      'next-steps.step3': { en: 'Restart the smooth-scroll daemon to apply changes.', zh: '重启 smooth-scroll 守护进程以应用更改。' },

      // Feature page
      'feature.hero.note': { en: 'System-wide smooth scrolling for Linux', zh: '适用于整个 Linux 桌面的平滑滚动' },
      'feature.hero.title': { en: 'One wheel tick should not feel like a jump.', zh: '滚轮每动一下，都不该像在跳格子。' },
      'feature.hero.subtitle': { en: 'Smooth Scroll turns raw mouse wheel ticks into continuous motion with a lightweight daemon and a real physics engine.', zh: 'Smooth Scroll 用轻量守护进程和真实物理引擎，把离散滚轮事件转换成连续、自然的滚动。' },
      'feature.smooth.title': { en: 'Smooth Scrolling', zh: '平滑滚动' },
      'feature.smooth.desc': { en: 'Raw wheel input usually arrives in hard 120-unit steps. Smooth Scroll can adapt travel to speed or preserve a configured distance while emitting smaller, timed steps.', zh: '原始滚轮输入通常是一段段 120 单位的跳变。Smooth Scroll 可以按速度调整行程，也可以保留配置的距离，并输出更细、更有节奏的滚动事件。' },
      'feature.smooth.off': { en: 'Native wheel', zh: '原生滚轮' },
      'feature.smooth.on': { en: 'Smooth Scroll on', zh: '开启 Smooth Scroll' },
      'feature.adaptive.kicker': { en: 'It reacts to your hand', zh: '速度跟随你的手感' },
      'feature.adaptive.title': { en: 'Slow means precise. Fast means far.', zh: '慢时精细，快时走得更远。' },
      'feature.adaptive.desc': { en: 'Speed mode measures how quickly wheel events arrive. Gentle scrolling stays controlled; quick bursts build speed, while Distance mode keeps each wheel tick at the configured distance.', zh: '速度模式会根据滚轮事件的间隔判断速度。轻轻滚动时更可控，快速连滚时会建立速度；距离模式则让每次滚轮保持配置的距离。' },
      'feature.adaptive.slow': { en: 'Slow roll', zh: '慢速滚动' },
      'feature.adaptive.fast': { en: 'Fast roll', zh: '快速滚动' },
      'feature.adaptive.burst': { en: 'Repeated burst', zh: '连续快速滚动' },
      'feature.adaptive.distance': { en: 'Distance', zh: '总距离' },
      'feature.adaptive.events': { en: 'Ticks', zh: '滚轮事件' },
      'feature.adaptive.avg': { en: 'Per tick', zh: '单次均值' },
      'feature.adaptive.mode': { en: 'Mode', zh: '模式' },
      'feature.freespin.kicker': { en: 'Let momentum carry the page', zh: '让页面自己保持惯性' },
      'feature.freespin.title': { en: 'Free Spin holds a clean cruise.', zh: '自由旋转，让滚动保持巡航。' },
      'feature.freespin.desc': { en: 'Press the Free Spin key while scrolling and the page keeps moving at a steady speed. Release it when you want normal damping back.', zh: '滚动时按下自由旋转按键，页面会以稳定速度继续移动。松开后恢复正常阻尼。' },
      'feature.freespin.with': { en: 'Free Spin', zh: '自由旋转' },
      'feature.autoscroll.kicker': { en: 'Set the pace, rest your hand', zh: '选好速度，让手歇一会儿' },
      'feature.autoscroll.title': { en: 'Auto Scroll follows your reading pace.', zh: '自动滚动，跟上你的阅读节奏。' },
      'feature.autoscroll.desc': { en: 'Set the scrolling speed with the pointer, then release the button and keep reading. Long pages move at your pace without repeatedly turning the wheel.', zh: '用指针调节滚动速度，松开按键后页面仍会继续滚动。浏览长文时，不必反复拨动滚轮，让内容跟上你的阅读节奏。' },
      'feature.autoscroll.demo': { en: 'Auto Scroll', zh: '自动滚动' },
      'feature.timeline.auto-scroll': { en: 'Hold Auto Scroll', zh: '按住自动滚动键' },
      'feature.timeline.auto-scroll-release': { en: 'Release · keep scrolling', zh: '松开 · 持续滚动' },
      'feature.timeline.auto-scroll-exit': { en: 'Press and release · exit', zh: '再次按下并松开 · 退出' },
      'feature.dragview.kicker': { en: 'For wide panes and long views', zh: '为宽内容和长视图准备' },
      'feature.dragview.title': { en: 'Drag View turns movement into scrolling.', zh: '拖拽视图，把鼠标移动变成滚动。' },
      'feature.dragview.desc': { en: 'Hold a key, move the mouse, and scan content beyond the viewport without wrestling tiny scrollbars or trackpad gestures.', zh: '按住指定按键并移动鼠标，就能浏览视口之外的内容，不必和细小滚动条或触控板手势较劲。' },
      'feature.more.kicker': { en: 'Built for daily desktop use', zh: '为日常桌面使用而构建' },
      'feature.more.title': { en: 'Small daemon, system-wide feel.', zh: '小守护进程，改变整个桌面的手感。' },
      'feature.more.desc': { en: 'Smooth Scroll stays close to Linux input plumbing: configurable, desktop-agnostic, and light enough to leave running.', zh: 'Smooth Scroll 贴近 Linux 输入层工作：可配置、不挑桌面环境，也足够轻量，适合长期运行。' },
      'feature.more.config.title': { en: 'Tune the physics', zh: '调整物理参数' },
      'feature.more.config.desc': { en: 'Edit parameters in the web configurator, preview the motion, then export TOML.', zh: '在 Web 配置器中编辑参数，预览滚动效果，然后导出 TOML。' },
      'feature.more.compat.title': { en: 'Works across desktops', zh: '跨桌面环境可用' },
      'feature.more.compat.desc': { en: 'GNOME, KDE, Xfce, X11, and Wayland are handled through libevdev and uinput.', zh: '通过 libevdev 与 uinput 支持 GNOME、KDE、Xfce、X11 和 Wayland。' },
      'feature.more.light.title': { en: 'Light by design', zh: '设计上保持轻量' },
      'feature.more.light.desc': { en: 'A dedicated real-time C++ input loop, a tiny binary, low CPU usage, and no runtime dependency stack.', zh: '独立的 C++ 实时输入循环，二进制体积小，CPU 占用低，无复杂运行时依赖。' },
      'feature.more.ipc.title': { en: 'Ready for integrations', zh: '可接入桌面集成' },
      'feature.more.ipc.desc': { en: 'Shared-memory IPC exposes daemon state for desktop controls and visualization plugins.', zh: '通过共享内存 IPC 暴露守护进程状态，便于桌面控制与可视化插件集成。' },
      'feature.timeline.scroll-up': { en: 'Wheel up', zh: '滚轮向上' },
      'feature.timeline.scroll-down': { en: 'Wheel tick', zh: '滚轮事件' },
      'feature.timeline.scroll-right': { en: 'Right scroll', zh: '向右滚动' },
      'feature.timeline.scroll-left': { en: 'Left scroll', zh: '向左滚动' },
      'feature.timeline.free-spin': { en: 'Hold Free Spin', zh: '按住自由旋转' },
      'feature.timeline.free-spin-release': { en: 'Release', zh: '松开按键' },
      'feature.timeline.drag-view': { en: 'Hold Drag View', zh: '按住拖拽视图' },
      'feature.timeline.drag-view-release': { en: 'Release', zh: '松开按键' },
      'feature.timeline.mouse-move': { en: 'Move mouse', zh: '移动鼠标' },
    };
    const entry = translations[key];
    if (!entry) return key;
    return currentLang === 'zh' ? (entry.zh || entry.en) : (entry.en || entry.zh);
  }

  return { lang, setLang, label, desc, t };
})();
