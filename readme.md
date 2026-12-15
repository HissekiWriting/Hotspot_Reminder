# 热点提示器

Windows 桌面托盘程序，每 3 秒检查一次已连接的 Wi-Fi。任一无线网卡的 SSID 与名单完全匹配时，主屏右下角会闪烁红字“热点网络连接中”。切换到其他网络或断开后，提示在下一次检查时消失。

## 使用

1. 将 HotspotReminder.exe 放在固定位置，双击启动。
2. 首次运行会打开设置。每行输入一个 Wi-Fi 名称，大小写和首尾空格均参与匹配。
3. 点击“保存并隐藏”。首次默认勾选登录启动，保存后生效。
4. 单击托盘里的蓝色信息图标重新设置，右击可退出。关闭设置窗口只隐藏窗口，未保存的编辑不会生效。

名单保存在当前用户注册表 Software\HotspotReminder。登录启动使用当前用户 Software\Microsoft\Windows\CurrentVersion\Run 下的 HotspotReminder 项。移动程序后请重新保存。删除程序前可取消勾选并保存，再从托盘退出。

## 限制

- 以主屏底部任务栏为基准估算 Wi-Fi 图标位置。托盘布局、自动隐藏及显示缩放可能导致偏移。提示层允许鼠标点击穿透。
- 部分 Windows 11 版本要求位置权限才能读取 SSID。如设置窗口提示权限不足，请检查系统设置中的“隐私和安全性 → 位置”。
- SSID 优先按 UTF-8 解码，失败时尝试系统代码页。

## 构建与验证

在 Windows 上将 MinGW-w64 的 bin 目录加入 PATH，运行 build.cmd。已使用 TDM-GCC 9.2.0 构建。

退出已有实例后，在 PowerShell 中运行以下命令。自检创建窗口、注册并移除托盘图标、调用无线网络查询、检查列表解析和 SSID 解码，并短暂显示提示层。退出码 0 表示自检通过，不要求当前连接热点。

```powershell
(Start-Process .\HotspotReminder.exe -ArgumentList '--test' -Wait -PassThru).ExitCode
```

手动验收时将当前 Wi-Fi 名称加入名单并保存，确认红字闪烁，再移除名称并保存，确认红字消失。勾选登录启动并保存后，重新登录检查托盘图标。
