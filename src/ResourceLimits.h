#pragma once
#include <cstdint>

// Each operation receives a copy of these limits. Changes to preferences never
// mutate an in-flight worker's budgets.
struct ResourceLimits {
    int toolInputMiB = 8,toolOutputMiB = 16;
    int markdownInputMiB = 8,markdownOutputMiB = 16;
    int scriptMemoryMiB = 128,scriptStackKiB = 2048,scriptTimeMs = 5000;
    int externalOutputMiB = 8;
    int printInputMiB = 64,printWindowKiB = 1024,printPages = 10000;
    int transformLineMiB = 16,transformRunMiB = 8;
    int diffLines = 1000000,diffHunks = 100000,diffTraceMiB = 32,diffWork = 16000000,diffDepth = 2048;
    int syntaxDiskMiB = 8192,syntaxLines = 64000000,syntaxTokenKiB = 1024,syntaxFolds = 100000;
    int udlNesting = 4096,udlStates = 1000000;
    int navigationSymbols = 100000,navigationRanges = 1000000,navigationDiskMiB = 8192,navigationTimeMs = 60000;
    int displayMiB = 1;
    int byteResults = 100000,byteReplacements = 1000000,byteGrowthMiB = 1024;
    int macroSteps = 100000,macroTimeMs = 300000,macroGrowthMiB = 16;
    int macroMemoryMiB = 32,macroLibraryMiB = 64,workspaceMiB = 16;
    int completionMemoryMiB = 16,completionTimeMs = 60000;
    int sessionMetadataMiB = 64,sessionArchiveGiB = 64;
    int selectionCount = 100000,selectionTextMiB = 16;
    int pageDraftMiB = 16,inputQueueMiB = 8,historyMemoryMiB = 8;
    int externalSettingsMiB = 16,externalCommandKiB = 1024;
    int navigationXmlMiB = 16,navigationSignatureKiB = 1024;
    int searchResults = 100000,searchReplacements = 10000000,searchMemoryMiB = 512;
    int searchTimeMs = 60000,searchGrowthMiB = 1024;
    int themeMiB = 16;
    int udlLibraryMiB = 32;
    int ordinarySaveMiB = 256,recoverySnapshotMiB = 256,navigationExpressionKiB = 1024;
    int layoutLineMiB = 64,layoutDiskMiB = 8192;
    int bookmarkRanges = 100000,ordinaryOpenMiB = 16;
    static uint64_t mib(int value) { return static_cast<uint64_t>(value)*1024*1024; }
    static uint64_t kib(int value) { return static_cast<uint64_t>(value)*1024; }
};

struct ResourceLimitField {
    const char *name,*label;
    int ResourceLimits::*member;
    int minimum,maximum;
};
inline constexpr ResourceLimitField resourceLimitFields[] = {
    {"toolInputMiB","文本工具输入（MiB）",&ResourceLimits::toolInputMiB,1,512},
    {"toolOutputMiB","文本工具结果（MiB）",&ResourceLimits::toolOutputMiB,1,1024},
    {"markdownInputMiB","Markdown 输入（MiB）",&ResourceLimits::markdownInputMiB,1,512},
    {"markdownOutputMiB","Markdown 结果（MiB）",&ResourceLimits::markdownOutputMiB,1,1024},
    {"scriptMemoryMiB","格式化与公式运行时内存（MiB）",&ResourceLimits::scriptMemoryMiB,16,4096},
    {"scriptStackKiB","格式化与公式栈（KiB）",&ResourceLimits::scriptStackKiB,128,16384},
    {"scriptTimeMs","格式化与公式时间（毫秒）",&ResourceLimits::scriptTimeMs,100,60000},
    {"externalOutputMiB","外部工具输出（MiB）",&ResourceLimits::externalOutputMiB,1,512},
    {"printInputMiB","普通文档打印输入（MiB）",&ResourceLimits::printInputMiB,1,512},
    {"printWindowKiB","单张打印页排版窗口（KiB）",&ResourceLimits::printWindowKiB,64,65536},
    {"printPages","全文打印页数",&ResourceLimits::printPages,1,1000000},
    {"transformLineMiB","流式文本处理单行（MiB）",&ResourceLimits::transformLineMiB,1,256},
    {"transformRunMiB","磁盘排序每段（MiB）",&ResourceLimits::transformRunMiB,1,256},
    {"diffLines","比较每侧行数",&ResourceLimits::diffLines,1,64000000},
    {"diffHunks","比较差异块数",&ResourceLimits::diffHunks,1,1000000},
    {"diffTraceMiB","比较回溯内存（MiB）",&ResourceLimits::diffTraceMiB,1,1024},
    {"diffWork","比较计算步数",&ResourceLimits::diffWork,1,1000000000},
    {"diffDepth","比较精确回溯深度",&ResourceLimits::diffDepth,1,100000},
    {"syntaxDiskMiB","全文语法缓存磁盘（MiB）",&ResourceLimits::syntaxDiskMiB,1,1048576},
    {"syntaxLines","全文语法行数",&ResourceLimits::syntaxLines,1,1000000000},
    {"syntaxTokenKiB","全文语法单个标记（KiB）",&ResourceLimits::syntaxTokenKiB,1,262144},
    {"syntaxFolds","每个视图折叠标题数",&ResourceLimits::syntaxFolds,1,1000000},
    {"udlNesting","词法器嵌套与原始分隔符数",&ResourceLimits::udlNesting,1,100000},
    {"udlStates","词法器增量状态数",&ResourceLimits::udlStates,1,10000000},
    {"navigationSymbols","函数列表结果数",&ResourceLimits::navigationSymbols,1,1000000},
    {"navigationRanges","函数列表注释与类区间数",&ResourceLimits::navigationRanges,1,10000000},
    {"navigationDiskMiB","函数列表缓存磁盘（MiB）",&ResourceLimits::navigationDiskMiB,1,1048576},
    {"navigationTimeMs","函数列表解析时间（毫秒）",&ResourceLimits::navigationTimeMs,100,3600000},
    {"displayMiB","屏幕导航排版上下文（MiB）",&ResourceLimits::displayMiB,1,256},
    {"byteResults","字节查找显示结果数",&ResourceLimits::byteResults,1,1000000},
    {"byteReplacements","字节替换次数",&ResourceLimits::byteReplacements,1,1000000000},
    {"byteGrowthMiB","字节替换增长（MiB）",&ResourceLimits::byteGrowthMiB,1,1048576},
    {"macroSteps","单次宏动作数",&ResourceLimits::macroSteps,1,10000000},
    {"macroTimeMs","单次宏时间（毫秒）",&ResourceLimits::macroTimeMs,1000,3600000},
    {"macroGrowthMiB","单次宏文本增长（MiB）",&ResourceLimits::macroGrowthMiB,1,1024},
    {"sessionMetadataMiB","会话元数据与普通快照（MiB）",&ResourceLimits::sessionMetadataMiB,1,512},
    {"sessionArchiveGiB","便携会话完整内容（GiB）",&ResourceLimits::sessionArchiveGiB,1,1048576},
    {"selectionCount","全文多选位置数",&ResourceLimits::selectionCount,1,1000000},
    {"selectionTextMiB","选区与书签文本输入与输出（MiB）",&ResourceLimits::selectionTextMiB,1,1024},
    {"pageDraftMiB","分页编辑草稿内存（MiB）",&ResourceLimits::pageDraftMiB,1,1024},
    {"inputQueueMiB","后台操作输入队列内存（MiB）",&ResourceLimits::inputQueueMiB,1,1024},
    {"historyMemoryMiB","撤销索引内存，超出转存磁盘（MiB）",&ResourceLimits::historyMemoryMiB,1,1024},
    {"macroMemoryMiB","宏录制与导入内存（MiB）",&ResourceLimits::macroMemoryMiB,1,1024},
    {"macroLibraryMiB","命名宏库内存与文件（MiB）",&ResourceLimits::macroLibraryMiB,1,1024},
    {"workspaceMiB","工作区元数据内存与文件（MiB）",&ResourceLimits::workspaceMiB,1,1024},
    {"completionMemoryMiB","全文补全与调用提示内存（MiB）",&ResourceLimits::completionMemoryMiB,1,1024},
    {"externalSettingsMiB","外部工具配置内存与文件（MiB）",&ResourceLimits::externalSettingsMiB,1,1024},
    {"externalCommandKiB","外部工具命令展开（KiB）",&ResourceLimits::externalCommandKiB,1,262144},
    {"navigationXmlMiB","函数列表 XML（MiB）",&ResourceLimits::navigationXmlMiB,1,1024},
    {"navigationSignatureKiB","函数声明、名称与参数（KiB）",&ResourceLimits::navigationSignatureKiB,1,262144},
    {"completionTimeMs","全文补全与调用提示时间（毫秒）",&ResourceLimits::completionTimeMs,100,3600000},
    {"searchResults","文本搜索结果数",&ResourceLimits::searchResults,1,1000000000},
    {"searchReplacements","文本替换次数",&ResourceLimits::searchReplacements,1,1000000000},
    {"searchMemoryMiB","文本搜索与替换内存（MiB）",&ResourceLimits::searchMemoryMiB,1,8192},
    {"searchTimeMs","文本搜索与替换时间（毫秒）",&ResourceLimits::searchTimeMs,100,3600000},
    {"searchGrowthMiB","文本替换增长（MiB）",&ResourceLimits::searchGrowthMiB,1,1048576},
    {"themeMiB","语法样式内存（MiB）",&ResourceLimits::themeMiB,1,1024},
    {"udlLibraryMiB","自定义语言库文件与内存（MiB）",&ResourceLimits::udlLibraryMiB,1,1024},
    {"ordinarySaveMiB","普通保存读取旧文件（MiB）",&ResourceLimits::ordinarySaveMiB,1,4096},
    {"recoverySnapshotMiB","普通恢复版本输入与读取（MiB）",&ResourceLimits::recoverySnapshotMiB,1,4096},
    {"navigationExpressionKiB","函数列表单条表达式（KiB）",&ResourceLimits::navigationExpressionKiB,1,262144},
    {"layoutLineMiB","屏幕折行排版单行文本（MiB）",&ResourceLimits::layoutLineMiB,1,256},
    {"layoutDiskMiB","全文屏幕行与字形缓存磁盘（MiB）",&ResourceLimits::layoutDiskMiB,1,1048576},
    {"bookmarkRanges","全文书签区间数",&ResourceLimits::bookmarkRanges,1,10000000},
    {"ordinaryOpenMiB","超过此大小自动分页编辑（MiB）",&ResourceLimits::ordinaryOpenMiB,1,16},
};
inline bool validateResourceLimits(const ResourceLimits &value) {
    for (const auto &field : resourceLimitFields)
        if (value.*(field.member) < field.minimum || value.*(field.member) > field.maximum) return false;
    return true;
}
inline bool operator==(const ResourceLimits &a,const ResourceLimits &b) {
    for (const auto &field : resourceLimitFields) if (a.*(field.member) != b.*(field.member)) return false;
    return true;
}
inline bool operator!=(const ResourceLimits &a,const ResourceLimits &b) { return !(a == b); }
