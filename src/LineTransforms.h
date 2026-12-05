#pragma once
#include "App.h"
#include "TextAlgorithms.h"

bool lineTransformCommand(Command command);
bool lineSortOrder(Command command,LineOrder &order,bool &descending);
bool preservesLineEndings(Command command);
std::string lineCommentPrefix(const std::string &lexer);
struct CommentSyntax { std::string line, open, close; };
CommentSyntax commentSyntax(const std::string &lexer,const CustomLanguage *custom = nullptr,const std::string &language = {},
    const EditorSettings *settings = nullptr);
bool lineCommentCommand(Command command);
bool streamCommentCommand(Command command);
std::string commentTextLine(const std::string &line,Command command,const CommentSyntax &syntax);
// Pure primitives shared by the memory and disk editors.
void transformTextLine(std::string &line,Command command,int tabWidth,
                       const std::string &prefix = {},bool uncomment = false);
bool transformTextLines(std::vector<std::string> &lines,Command command,int tabWidth,
                        const std::string &lexer,std::string &error,const LineSortOptions &options = {});
