#include "PlatformTrash.h"
#import <Foundation/Foundation.h>

bool platformTrash(const std::string &path,std::string &error,std::string *trashedPath) {
    @autoreleasepool {
        NSString *name = [[NSFileManager defaultManager] stringWithFileSystemRepresentation:path.c_str() length:path.size()];
        if (!name) { error = "文件路径无法转换，未移入废纸篓。"; return false; }
        NSURL *result = nil;
        NSError *failure = nil;
        if (![[NSFileManager defaultManager] trashItemAtURL:[NSURL fileURLWithPath:name]
                resultingItemURL:&result error:&failure]) {
            error = "移入废纸篓失败："+std::string(failure.localizedDescription.UTF8String ?: "系统未完成操作");
            return false;
        }
        if (trashedPath) *trashedPath = result.path.fileSystemRepresentation ?: "";
        return true;
    }
}
