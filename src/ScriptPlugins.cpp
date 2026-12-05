#include "ScriptPlugins.h"
#include "AtomicFile.h"
#include "TextEncoding.h"
extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <utility>

namespace {
constexpr size_t memoryLimit = 64*1024*1024, textLimit = 8*1024*1024;
struct Runtime {
    ScriptResult result;
    size_t allocated = 0, instructions = 0;
    std::chrono::steady_clock::time_point deadline;
};
void *allocate(void *ud,void *ptr,size_t oldSize,size_t newSize) {
    auto &r = *static_cast<Runtime *>(ud);
    if (!ptr) oldSize = 0;
    if (newSize == 0) { std::free(ptr); r.allocated -= oldSize; return nullptr; }
    if (newSize > memoryLimit || r.allocated-oldSize > memoryLimit-newSize) return nullptr;
    auto *next = std::realloc(ptr,newSize);
    if (next) r.allocated = r.allocated-oldSize+newSize;
    return next;
}
Runtime &runtime(lua_State *l) { return **static_cast<Runtime **>(lua_getextraspace(l)); }
void budget(lua_State *l,lua_Debug *) {
    auto &r = runtime(l); r.instructions += 1000;
    if (r.instructions > 2000000 || std::chrono::steady_clock::now() > r.deadline)
        luaL_error(l,"script execution budget exceeded");
}
int text(lua_State *l) { const auto &s = runtime(l).result.text; lua_pushlstring(l,s.data(),s.size()); return 1; }
int selection(lua_State *l) {
    const auto &r = runtime(l).result;
    lua_pushlstring(l,r.text.data()+r.start,r.end-r.start);
    lua_pushinteger(l,static_cast<lua_Integer>(r.start)); lua_pushinteger(l,static_cast<lua_Integer>(r.end)); return 3;
}
int path(lua_State *l) { const auto &s = runtime(l).result.path; lua_pushlstring(l,s.data(),s.size()); return 1; }
int replace(lua_State *l) {
    auto &r = runtime(l).result;
    const auto start = luaL_checkinteger(l,1), end = luaL_checkinteger(l,2);
    size_t length = 0; const char *value = luaL_checklstring(l,3,&length);
    if (start < 0 || end < start || static_cast<lua_Unsigned>(end) > r.text.size() ||
        length > textLimit || r.text.size()-static_cast<size_t>(end-start) > textLimit-length)
        return luaL_error(l,"invalid range or text exceeds 8 MiB");
    auto boundary = [&](size_t i) { return i == r.text.size() || (static_cast<unsigned char>(r.text[i])&0xC0) != 0x80; };
    if (!boundary(static_cast<size_t>(start)) || !boundary(static_cast<size_t>(end)))
        return luaL_error(l,"range splits a UTF-8 character");
    // No Lua API calls while C++ temporaries are live: Lua errors use longjmp.
    try {
        r.text.replace(static_cast<size_t>(start),static_cast<size_t>(end-start),value,length);
        r.start = static_cast<size_t>(start); r.end = r.start+length;
    } catch (...) { return luaL_error(l,"host allocation failed"); }
    return 0;
}
int setText(lua_State *l) {
    size_t length = 0; const char *s = luaL_checklstring(l,1,&length);
    if (length > textLimit) return luaL_error(l,"text exceeds 8 MiB");
    try { auto &r = runtime(l).result; r.text.assign(s,length); r.start = r.end = 0; }
    catch (...) { return luaL_error(l,"host allocation failed"); }
    return 0;
}
int log(lua_State *l) {
    size_t length = 0; const char *s = luaL_checklstring(l,1,&length); auto &out = runtime(l).result.output;
    if (length > 65536 || out.size() > 65536-length) return luaL_error(l,"log exceeds 64 KiB");
    try { out.append(s,length); if (out.size() < 65536) out += '\n'; }
    catch (...) { return luaL_error(l,"host allocation failed"); }
    return 0;
}
int initialize(lua_State *l) {
    for (const auto &lib : {std::pair<const char *,lua_CFunction>{"_G",luaopen_base},
        {"table",luaopen_table},{"string",luaopen_string},{"math",luaopen_math},{"utf8",luaopen_utf8}}) {
        luaL_requiref(l,lib.first,lib.second,1); lua_pop(l,1);
    }
    for (const char *name : {"dofile","loadfile","load","collectgarbage"}) { lua_pushnil(l); lua_setglobal(l,name); }
    // pcall/xpcall must not catch the execution-budget hook and resume forever.
    for (const char *name : {"pcall","xpcall"}) { lua_pushnil(l); lua_setglobal(l,name); }
    // Pattern matching can run arbitrarily long inside a single VM instruction.
    lua_getglobal(l,"string");
    for (const char *name : {"find","match","gmatch","gsub"}) { lua_pushnil(l); lua_setfield(l,-2,name); }
    lua_pop(l,1);
    const luaL_Reg api[] = {{"text",text},{"selection",selection},{"replace",replace},{"set_text",setText},{"path",path},{"log",log},{nullptr,nullptr}};
    luaL_newlib(l,api); lua_pushinteger(l,1); lua_setfield(l,-2,"api_version"); lua_setglobal(l,"editor");
    return 0;
}
int invoke(lua_State *l) {
    if (!lua_istable(l,1)) return luaL_error(l,"plugin must return {api_version=1, run=function() ... end}");
    lua_pushliteral(l,"api_version"); lua_rawget(l,1);
    const bool version = lua_isinteger(l,-1) && lua_tointeger(l,-1) == 1; lua_pop(l,1);
    lua_pushliteral(l,"run"); lua_rawget(l,1);
    if (!version || !lua_isfunction(l,-1)) return luaL_error(l,"unsupported plugin API or missing run function");
    lua_call(l,0,0); return 0;
}
bool utf8(const std::string &s,size_t limit,bool nul = true) {
    std::string bytes,error; return s.size() <= limit && (nul || s.find('\0') == std::string::npos) &&
        TextEncoding::encode(s,"UTF-8",bytes,error);
}
}
ScriptResult runScriptPlugin(const std::string &source,const ScriptInput &input) {
    Runtime r; static_cast<ScriptInput &>(r.result) = input;
    if (!utf8(source,1024*1024,false) || !utf8(input.text,textLimit) || input.start > input.end || input.end > input.text.size()) {
        r.result.error = "脚本、文档或选区超出范围或 UTF-8 无效。"; return r.result;
    }
    auto *l = lua_newstate(allocate,&r);
    if (!l) { r.result.error = "无法创建脚本运行时。"; return r.result; }
    *static_cast<Runtime **>(lua_getextraspace(l)) = &r;
    r.deadline = std::chrono::steady_clock::now()+std::chrono::milliseconds(500);
    lua_sethook(l,budget,LUA_MASKCOUNT,1000);
    lua_pushcfunction(l,initialize);
    int status = lua_pcall(l,0,0,0);
    if (status == LUA_OK) status = luaL_loadbufferx(l,source.data(),source.size(),"plugin","t");
    if (status == LUA_OK) status = lua_pcall(l,0,1,0);
    if (status == LUA_OK) {
        lua_pushcfunction(l,invoke); lua_insert(l,-2); status = lua_pcall(l,1,0,0);
    }
    if (status != LUA_OK) {
        const char *error = lua_type(l,-1) == LUA_TSTRING ? lua_tostring(l,-1) : nullptr;
        r.result.error = error ? error : "Lua 执行失败或内存不足。";
    }
    lua_close(l);
    if (r.result.error.empty() && !utf8(r.result.text,textLimit)) r.result.error = "插件输出不是有效 UTF-8。";
    if (r.result.error.empty() && !utf8(r.result.output,65536)) r.result.error = "插件日志不是有效 UTF-8。";
    r.result.success = r.result.error.empty(); return std::move(r.result);
}
bool validateScriptPlugins(const std::vector<ScriptPlugin> &plugins) {
    if (plugins.size() > 64) return false;
    size_t total = 0; std::vector<std::string> names;
    for (const auto &p : plugins) {
        if (p.name.empty() || !utf8(p.name,128,false) || p.name.find_first_of("\r\n") != std::string::npos ||
            !utf8(p.source,1024*1024,false) || std::find(names.begin(),names.end(),p.name) != names.end()) return false;
        names.push_back(p.name); total += p.source.size(); if (total > 8*1024*1024) return false;
    }
    return true;
}
bool saveScriptPlugins(const std::string &path,const std::vector<ScriptPlugin> &plugins) {
    if (!validateScriptPlugins(plugins)) return false;
    std::ostringstream out; out << "NotepadSharpPlugins1\n" << plugins.size() << '\n';
    for (const auto &p : plugins) out << std::quoted(p.name) << ' ' << std::quoted(p.source) << '\n';
    std::string error; return writeFileAtomic(path,out.str(),error);
}
bool loadScriptPlugins(const std::string &path,std::vector<ScriptPlugin> &plugins) {
    std::error_code ec; const auto size = std::filesystem::file_size(std::filesystem::u8path(path),ec);
    if (ec || size > 17*1024*1024) return false;
    std::ifstream in(std::filesystem::u8path(path),std::ios::binary); std::string magic; size_t count = 0;
    std::getline(in,magic); if (magic != "NotepadSharpPlugins1" || !(in >> count) || count > 64) return false;
    std::vector<ScriptPlugin> result(count);
    for (auto &p : result) if (!(in >> std::quoted(p.name) >> std::quoted(p.source))) return false;
    in >> std::ws; if (!in.eof() || !validateScriptPlugins(result)) return false;
    plugins = std::move(result); return true;
}
