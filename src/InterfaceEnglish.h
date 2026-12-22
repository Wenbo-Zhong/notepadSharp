#pragma once
#include <map>
#include <string>

inline std::string interfaceEnglish(const std::string &source) {
    static const std::map<std::string,std::string> text{
        {"Markdown 预览","Markdown preview"},{"刷新","Refresh"},{"导出 HTML","Export HTML"},{"自动刷新","Auto refresh"},
        {"导出预览","Export preview"},{"打印预览","Print preview"},{"关闭","Close"},{"打印","Print"},
        {"首页","First"},{"上一页","Previous"},{"下一页","Next"},{"末页","Last"},{"跳转","Go to"},{"缩放","Zoom"},{"页码","Page"},
        {"放大","Zoom in"},{"缩小","Zoom out"},
        {"第 $PAGE$ 页，共 $PAGES$ 页","Page $PAGE$ of $PAGES$"},{"第 $PAGE$ 页","Page $PAGE$"},
        {"GFM · 表格 / 任务 / 脚注 / 公式 · 本地图片 · 远程图片可点击打开",
            "GFM · Tables / tasks / footnotes / math · Local images · Click remote images to open"},
        {"文件比较与合并","Compare and merge files"},{"文件比较","File comparison"},{"目录比较","Directory comparison"},
        {"上一个","Previous"},{"下一个","Next"},{"选定块 左 → 右","Selected block: left → right"},
        {"选定块 右 → 左","Selected block: right → left"},{"保存左侧","Save left"},{"保存右侧","Save right"},
        {"只显示差异","Show differences only"},{"相对路径","Relative path"},{"状态","Status"},{"同步模式","Sync mode"},
        {"同步预览 左 → 右","Preview sync: left → right"},{"同步预览 右 → 左","Preview sync: right → left"},
        {"应用同步预览","Apply sync preview"},{"回滚上次同步","Roll back last sync"},{"重新比较","Compare again"},
        {"冲突保留左侧","Keep left on conflict"},{"冲突保留右侧","Keep right on conflict"},{"跳过选中项","Skip selected"},
        {"复制（保留目标独有文件）","Copy (keep files unique to target)"},{"镜像（删除目标多余内容）","Mirror (delete extra target contents)"},
        {"双向（按上次同步状态判断）","Two-way (use previous sync state)"},
        {"正在后台扫描…","Scanning in background…"},{"版本备份与恢复管理","Manage backups and recovery"},
        {"左 $LEFT$ 行 ↔ 右 $RIGHT$ 行 · $LEFT_BYTES$ / $RIGHT_BYTES$ 字节",
            "Left line $LEFT$ ↔ right line $RIGHT$ · $LEFT_BYTES$ / $RIGHT_BYTES$ bytes"},
        {"$COUNT$ 个差异块","Difference blocks: $COUNT$"},{" · 有未保存的合并"," · Unsaved merge"},
        {"相同","Identical"},{"目录","Directory"},{"仅左侧","Left only"},{"仅右侧","Right only"},{"不同","Different"},
        {"正在比较 · $COUNT$ 个条目","Comparing · $COUNT$ entries"},{"比较完成 · $COUNT$ 个条目","Comparison complete · $COUNT$ entries"},
        {"正在生成同步预览 · $FILES$ 文件 · $BYTES$ 字节","Preparing sync preview · $FILES$ files · $BYTES$ bytes"},
        {"正在同步 · $FILES$ 文件 · $BYTES$ 字节","Syncing · $FILES$ files · $BYTES$ bytes"},
        {"预览 $COUNT$ 项 · $SOURCE$ ↔ $TARGET$；双击解决冲突，可多选应用；空预览可建立基线。",
            "Preview $COUNT$ items · $SOURCE$ ↔ $TARGET$; double-click to resolve conflicts, select multiple to apply; an empty preview can establish a baseline."},
        {"整次同步已回滚；请重新比较。","The sync was rolled back; compare again."},
        {"同步完成 $COUNT$ 项；可整次回滚。\n日志：$LOG$","Synced $COUNT$ items; the entire sync can be rolled back.\nLog: $LOG$"},
        {"选中项存在未解决冲突，请双击冲突行或使用上方按钮选择保留哪一侧。",
            "The selection has unresolved conflicts. Double-click a conflict or choose which side to keep using the buttons above."},
        {"文件比较已关闭；此目录列表是扫描时的快照。","File comparison closed; this directory list is a snapshot from the scan."},
        {"恢复","Recovery"},{"备份","Backup"},
        {"暂无历史版本。保存现有文件或自动恢复快照时会按设置保留版本。",
            "No history yet. Saving existing files or creating recovery snapshots retains versions according to settings."},
        {"类型","Type"},{"时间","Time"},{"来源","Source"},{"字节","Bytes"},{"恢复为副本","Restore as copy"},{"删除选中版本","Delete selected version"},
        {"选择版本查看内容；恢复会打开未保存副本。原文件仍由保存操作处理。",
            "Select a version to preview it. Restore opens an unsaved copy; save it to update the original file."},
        {"确认宏与工具配置","Confirm macro and tool configuration"},{"确认本机配置","Confirm local configuration"},
        {"请核对各文件中的命令。确认后在本机启用，并重新载入这些配置。",
            "Review the commands in each file. Confirm to enable them locally and reload the configuration."},
        {"确定","OK"},{"取消","Cancel"},{"复制全部","Copy all"},{"复制信息","Copy information"},
        {"设置更新代理服务器","Set updater proxy"},{"更新代理","Updater proxy"},{"NotepadSharp 更新","NotepadSharp update"},
        {"代理地址（http://服务器:端口；留空直接连接）","Proxy URL (http://server:port; leave empty for a direct connection)"},
        {"请输入 http:// 或 https:// 代理地址，或留空直接连接。","Enter an HTTP or HTTPS proxy URL, or leave it empty for a direct connection."},
        {"当前已是最新发布版本。","You already have the latest released version."}
    };
    const auto found = text.find(source);
    return found == text.end() ? source : found->second;
}
