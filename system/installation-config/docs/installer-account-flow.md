# 安装与首次启动（2026-12-09）

流程：欢迎 → 地区与时区 → 软件选择 → 分区 → 摘要 → 安装 → 完成。

安装器不再创建登录用户。`displaymanager` 写入 `lingmo-initial-setup` 系统用户和会话的自动登录；首次启动由该会话收集用户名、全名、密码和主机名，root helper 创建账户后重启进入 `lingmo-wayland`。后续登录直接进入桌面。

用户名 1–32 位、以小写字母开头；密码 1–64 位且两次输入一致，不再使用 libpwquality；主机名可自定义。用户创建后自动加入 `sudo`、`audio`、`video` 等默认组，并在 zsh 可用时使用 zsh。

`services-systemd` 不启用 firstboot.service；`lingmo-initial-setup` 的 path/service 由该包自身安装并启用。

sources-media、sources-media-unmount 和 sources-final 使用 Calamares rootMountPoint，不再根据宿主 mount 文本猜测目标目录。临时源卸载不执行 apt update；最终清除所有启用的 file:/cdrom: 源（包含 .list、.sources 和混合 URI），保留远程 Lingmo 源。移除 /etc/debian_chroot 和 Live 专用安装器自启动文件，避免安装后仍显示 (live) 或启动安装器。

需同步交付 lingmo-installer、lingmo-installer-config、lingmo-builder 和 lingmo-initial-setup。
