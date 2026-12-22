# NotepadSharp 更新

帮助菜单中的“升级 NotepadSharp”检查 `stable.xml`。代理配置同时用于清单和安装包；留空明确使用直接连接。下载时保持 HTTPS 校验，限制清单为 64 KiB、安装包为 512 MiB；用户可取消。只有完整大小与 SHA-256 都符合清单的安装包才会落盘并打开。安装仍由用户保存文档、退出程序后完成。

当前清单版本是 `1.0.0`，没有发布安装包。清单必须先合入远端 `main`，线上检查才能使用它。不能以本地模拟传输成功宣称线上安装已通过。

发布步骤：

1. 修改 CMake 项目版本，编译并执行回归。
2. 在相应系统执行 `cpack --config <build>/CPackConfig.cmake`。macOS 得到 `.dmg`（应用内依赖由 BundleUtilities 收集），Windows 得到 NSIS `.exe`（需安装 NSIS，CI 使用静态 wxWidgets、curl 和 MSVC 运行库），Linux 得到 `.tar.gz`（需要目标系统兼容的 wxGTK 与 curl 运行库）。多配置构建加 `-C Release`。macOS 发布前完成签名与公证。
3. 将各平台包发布到本仓库 GitHub Release，记录实际大小和 SHA-256。
4. 将如下条目写入 `stable.xml`，版本、系统和架构与包匹配，再合入 `main`。多个平台分别写一条；缺少对应包的客户端会明确报告。
5. 在真实客户端从帮助菜单执行检查、下载、打开包与安装验收。保存文档并退出后，macOS 将 DMG 中的应用拖入“应用程序”，Windows 按安装程序完成升级；Linux 解压后替换应用目录，再启动新版本。当前入口不自动退出或替换正在运行的程序。

```xml
<NotepadSharpUpdate version="1.1.0">
  <Package platform="macos" architecture="arm64"
    url="https://github.com/Wenbo-Zhong/notepadSharp/releases/download/v1.1.0/NotepadSharp-1.1.0-macos-arm64.dmg"
    extension=".dmg" bytes="实际字节数" sha256="实际64位小写十六进制校验值"/>
</NotepadSharpUpdate>
```

`platform` 支持 `macos`、`windows`、`linux`；`architecture` 支持 `arm64`、`x64`。版本使用三段非负整数。清单写入之前须先完成对应版本的包发布。
