#pragma once
namespace Scintilla::Internal {
NSNativeLayoutPtr CaptureHostLayout(const EditModel &model,const ViewStyle &style,const EditView &view,Surface &surface,int width,uint64_t lineOffset);
uint64_t HostLayoutFingerprint(const EditModel &model,const ViewStyle &style,const EditView &view,uint64_t lineOffset);
}
