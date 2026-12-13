
// ================================================================================
// Telegram bot: t.me/imguisource_bot
// Telegram channel (ImGui Source): t.me/ImGui_Source_FIXNEY
// Telegram channel (shit src 🧨): t.me/il2cpp_src
// ================================================================================

#pragma once
// Windows process, profile-name and environment primitives.
// Shared account transactions and the common desktop runtime live in shared*.hpp.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <appmodel.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shellapi.h>
#include <gdiplus.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include <stdexcept>
#include <sstream>
#include <cwctype>

namespace fs = std::filesystem;
using std::wstring;
using std::vector;

namespace target {
constexpr auto packageFamily = L"OpenAI.Codex_2p2nqsd0c76g0";
constexpr auto desktopEnvironment = L"CODEX_ELECTRON_USER_DATA_PATH";
constexpr auto homeEnvironment = L"CODEX_HOME";
constexpr auto relativeExe = L"app\\ChatGPT.exe";
}

std::string utf8(const wstring& s) {
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    if (!n) throw std::runtime_error("Unicode encoding failed");
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}
wstring wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (!n) throw std::runtime_error("Invalid UTF-8 text");
    wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}
[[noreturn]] void fail(const char* action, DWORD code = GetLastError()) {
    throw std::runtime_error(std::string(action) + " (Windows " + std::to_string(code) + ")");
}
wstring readText(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot read profile name");
    std::string s((std::istreambuf_iterator<char>(in)), {});
    if (s.size() > 4096) throw std::runtime_error("Profile name file is too large");
    return wide(s);
}
void writeText(const fs::path& path, const wstring& text) {
    fs::create_directories(path.parent_path());
    fs::path tmp = path; tmp += L".tmp-" + std::to_wstring(GetCurrentProcessId());
    auto bytes = utf8(text);
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) fail("Create metadata");
    DWORD written = 0;
    bool ok = WriteFile(f, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) && written == bytes.size();
    DWORD error = ok ? ERROR_SUCCESS : GetLastError();
    if (ok && !FlushFileBuffers(f)) { ok = false; error = GetLastError(); }
    CloseHandle(f);
    if (!ok) { DeleteFileW(tmp.c_str()); fail("Write metadata", error); }
    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        error = GetLastError(); DeleteFileW(tmp.c_str()); fail("Commit metadata", error);
    }
}
wstring knownFolder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    HRESULT hr = SHGetKnownFolderPath(id, 0, nullptr, &p);
    if (FAILED(hr)) fail("Find Windows folder", static_cast<DWORD>(hr));
    wstring result(p); CoTaskMemFree(p); return result;
}
fs::path ownExe() {
    vector<wchar_t> b(32768);
    DWORD n = GetModuleFileNameW(nullptr, b.data(), static_cast<DWORD>(b.size()));
    if (!n || n >= b.size()) fail("Find launcher path");
    return wstring(b.data(), n);
}
wstring quote(const wstring& arg) {
    wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') { ++slashes; continue; }
        if (c == L'\"') { out.append(slashes * 2 + 1, L'\\'); out += c; }
        else { out.append(slashes, L'\\'); out += c; }
        slashes = 0;
    }
    out.append(slashes * 2, L'\\'); out += L'\"'; return out;
}
bool validId(const wstring& id) {
    if (id.size() != 36) return false;
    for (size_t i=0; i<id.size(); ++i) {
        bool dash = i==8 || i==13 || i==18 || i==23;
        if (dash ? id[i]!=L'-' : !((id[i]>=L'0'&&id[i]<=L'9')||(id[i]>=L'a'&&id[i]<=L'f'))) return false;
    }
    return true;
}
wstring newId() {
    GUID g{};
    if (FAILED(CoCreateGuid(&g))) throw std::runtime_error("Cannot create profile ID");
    wchar_t b[40]{}; StringFromGUID2(g, b, 40);
    wstring result(b+1,36);
    std::transform(result.begin(), result.end(), result.begin(), [](wchar_t c){ return static_cast<wchar_t>(towlower(c)); });
    return result;
}
wstring validName(wstring name) {
    auto white = [](wchar_t c){ return iswspace(c)!=0; };
    while (!name.empty() && white(name.back())) name.pop_back();
    while (!name.empty() && white(name.front())) name.erase(name.begin());
    if (name.empty() || name.size()>60 || std::any_of(name.begin(),name.end(),[](wchar_t c){return c<32;}))
        throw std::runtime_error("Имя аккаунта должно содержать от 1 до 60 символов.");
    return name;
}
struct Profile { wstring id, name; bool primary() const { return id==L"default"; } };
struct Store {
    fs::path root;
    vector<Profile> load() const {
        vector<Profile> out;
        if (!fs::exists(root/L"default-removed")) {
            auto name=fs::exists(root/L"default-name.txt")?validName(readText(root/L"default-name.txt")):L"Аккаунт Codex";
            if(name==L"Основной аккаунт")name=L"Аккаунт Codex";
            out.push_back({L"default",name});
        }
        auto profiles=root/L"profiles";
        if (fs::exists(profiles)) for (const auto& e : fs::directory_iterator(profiles)) {
            auto id=e.path().filename().wstring();
            if (e.is_directory() && !e.is_symlink() && validId(id) && fs::exists(e.path()/L"name.txt"))
                out.push_back({id,validName(readText(e.path()/L"name.txt"))});
        }
        std::sort(out.begin(),out.end(),[](const Profile&a,const Profile&b){return a.name<b.name;});
        return out;
    }
    fs::path dir(const Profile& p) const {
        if (!validId(p.id)) throw std::runtime_error("Invalid isolated profile ID");
        return root/L"profiles"/p.id;
    }
    Profile add(const wstring& name) const {
        Profile p{newId(),validName(name)};
        writeText(dir(p)/L"name.txt",p.name); return p;
    }
    void rename(const Profile& p,const wstring& name) const {
        writeText(p.primary()?root/L"default-name.txt":dir(p)/L"name.txt",validName(name));
    }
};
fs::path findCodex() {
    UINT32 count=0,chars=0;
    LONG rc=GetPackagesByPackageFamily(target::packageFamily,&count,nullptr,&chars,nullptr);
    if (rc!=ERROR_INSUFFICIENT_BUFFER || !count) throw std::runtime_error("Codex не найден. Сначала установите официальное приложение Codex.");
    vector<PWSTR> names(count); vector<wchar_t> buffer(chars);
    rc=GetPackagesByPackageFamily(target::packageFamily,&count,names.data(),&chars,buffer.data());
    if(rc!=ERROR_SUCCESS) fail("Find Codex package",static_cast<DWORD>(rc));
    for(UINT32 i=0;i<count;++i) {
        UINT32 len=0;
        if(GetPackagePathByFullName(names[i],&len,nullptr)!=ERROR_INSUFFICIENT_BUFFER) continue;
        vector<wchar_t> path(len);
        if(GetPackagePathByFullName(names[i],&len,path.data())==ERROR_SUCCESS) {
            fs::path exe=fs::path(path.data())/target::relativeExe;
            if(fs::is_regular_file(exe)) return exe;
        }
    }
    throw std::runtime_error("Исполняемый файл Codex не найден.");
}
struct LessInsensitive { bool operator()(const wstring&a,const wstring&b) const {return _wcsicmp(a.c_str(),b.c_str())<0;} };
using Env=std::map<wstring,wstring,LessInsensitive>;
bool stripEnv(const wstring& name) {
    wstring n=name; std::transform(n.begin(),n.end(),n.begin(),[](wchar_t c){return static_cast<wchar_t>(towupper(c));});
    return n.starts_with(L"CODEX_") || n.starts_with(L"OPENAI_") || n.starts_with(L"ELECTRON_") ||
           n==L"NODE_OPTIONS" || n==L"NODE_PATH";
}
Env launchEnv(const Store& store,const Profile& profile) {
    Env env;
    LPWCH block=GetEnvironmentStringsW();
    if(!block) fail("Read environment");
    for(const wchar_t* p=block;*p;p+=wcslen(p)+1) {
        wstring line(p); size_t pos=line.find(L'=',line.starts_with(L'=')?1:0);
        if(pos!=wstring::npos && !stripEnv(line.substr(0,pos))) env.emplace(line.substr(0,pos),line.substr(pos+1));
    }
    FreeEnvironmentStringsW(block);
    if(!profile.primary()) {
        auto dir=store.dir(profile);
        env[target::homeEnvironment]=(dir/L"codex").wstring();
        env[target::desktopEnvironment]=(dir/L"desktop").wstring();
    }
    return env;
}
vector<wchar_t> envBlock(const Env& env) {
    vector<wchar_t> out;
    for(const auto& [k,v]:env) {
        wstring line=k+L"="+v;
        out.insert(out.end(),line.begin(),line.end()); out.push_back(0);
    }
    out.push_back(0); if(out.size()==1) out.push_back(0); return out;
}
DWORD spawn(const fs::path& exe,const vector<wstring>& args,const Env& env,bool wait=false,DWORD timeout=15000,bool hidden=false) {
    wstring command=quote(exe.wstring());
    for(const auto& arg:args) command+=L" "+quote(arg);
    auto block=envBlock(env);
    STARTUPINFOW si{sizeof(si)}; si.dwFlags=STARTF_USESHOWWINDOW; si.wShowWindow=hidden?SW_HIDE:SW_SHOWNORMAL;
    PROCESS_INFORMATION pi{};
    if(!CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_UNICODE_ENVIRONMENT|(hidden?CREATE_NO_WINDOW:0),
                       block.data(),exe.parent_path().c_str(),&si,&pi)) fail("Start Codex");
    CloseHandle(pi.hThread);
    DWORD pid=pi.dwProcessId;
    if(wait) {
        DWORD result=WaitForSingleObject(pi.hProcess,timeout);
        if(result!=WAIT_OBJECT_0) {CloseHandle(pi.hProcess);throw std::runtime_error("Child did not finish in time");}
        DWORD code=1;GetExitCodeProcess(pi.hProcess,&code);CloseHandle(pi.hProcess);
        if(code!=0) throw std::runtime_error("Child returned "+std::to_string(code));
    } else CloseHandle(pi.hProcess);
    return pid;
}
