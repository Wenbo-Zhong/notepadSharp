#pragma once
#include "CustomLanguages.h"
#include <string>
namespace Scintilla { class ILexer5; }
// Host lexers use their own language grammar, with C-style theme identifiers.
Scintilla::ILexer5 *createLanguageLexer(const std::string &name,const UdlLimits &limits = {});
