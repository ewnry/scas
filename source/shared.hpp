
// ================================================================================
// Bot: @imguisource_bot | TG: @ImGui_Source_FIXNEY & @il2cpp_src
// ================================================================================

#pragma once
#include "stats.hpp"
#include <wincrypt.h>
#include <wbemidl.h>
#include <functional>

std::string readBinary(const fs::path& path,size_t maximum=1024*1024) {
    std::ifstream file(path,std::ios::binary);
    if(!file)throw std::runtime_error("Не удалось прочитать сохранённый вход.");
    std::string bytes((std::istreambuf_iterator<char>(file)),{});
    if(bytes.size()>maximum)throw std::runtime_error("Файл входа превышает допустимый размер.");
    return bytes;
}
void writeBinary(const fs::path& path,const std::string& bytes) {
    fs::create_directories(path.parent_path());
    auto temp=path;temp+=L".tmp-"+std::to_wstring(GetCurrentProcessId());
    WinHandle file(CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr));
    if(file.h==INVALID_HANDLE_VALUE)fail("Create saved login");
    DWORD written=0;
    bool ok=WriteFile(file.h,bytes.data(),static_cast<DWORD>(bytes.size()),&written,nullptr)&&written==bytes.size()&&FlushFileBuffers(file.h);
    DWORD error=GetLastError();file.close();
    if(!ok){DeleteFileW(temp.c_str());fail("Write saved login",error);}
    if(!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
        error=GetLastError();DeleteFileW(temp.c_str());fail("Commit saved login",error);
    }
}
std::string authIdentity(const std::string& bytes) {
    auto auth=Json::parse(bytes,nullptr,false);
    if(!auth.is_object())throw std::runtime_error("Сохранённый вход повреждён. Войдите в аккаунт повторно.");
    if(auth.contains("tokens")&&auth["tokens"].is_object()) {
        const auto& tokens=auth["tokens"];
        if(tokens.value("access_token",std::string()).empty()||tokens.value("account_id",std::string()).empty())
            throw std::runtime_error("Сохранённый вход неполный. Войдите повторно.");
        return tokens.at("account_id").get<std::string>();
    }
    throw std::runtime_error("Переключение сохранённых аккаунтов поддерживает вход через ChatGPT.");
}
std::string protectLogin(const std::string& bytes,bool decrypt=false) {
    DATA_BLOB input{static_cast<DWORD>(bytes.size()),reinterpret_cast<BYTE*>(const_cast<char*>(bytes.data()))},output{};
    BOOL ok=decrypt?CryptUnprotectData(&input,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&output):
        CryptProtectData(&input,L"Codex Account Switch",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&output);
    if(!ok)throw std::runtime_error("Windows не удалось обработать сохранённый вход этого пользователя.");
    std::string result(reinterpret_cast<char*>(output.pbData),output.cbData);
    SecureZeroMemory(output.pbData,output.cbData);LocalFree(output.pbData);return result;
}
struct AccountTransactionLock {
    WinHandle handle;
    AccountTransactionLock() {
        handle.h=CreateMutexW(nullptr,FALSE,L"Local\\CodexAccountSwitch-SharedAccountTransaction");
        if(!handle.h)fail("Create account switch lock");
        DWORD result=WaitForSingleObject(handle.h,0);
        if(result!=WAIT_OBJECT_0&&result!=WAIT_ABANDONED)throw std::runtime_error("Другое переключение ещё выполняется.");
    }
    ~AccountTransactionLock(){if(handle.h)ReleaseMutex(handle.h);}
};
struct SharedAccounts {
    Store store;fs::path home,desktopData;bool testPaths=false;
    fs::path stateFile()const{return store.root/L"shared-account.json";}
    fs::path journalFile()const{return store.root/L"switch-pending.json";}
    fs::path accountDir(const Profile& p)const {
        if(!p.primary()&&!validId(p.id))throw std::runtime_error("Invalid account ID");
        return store.root/L"accounts"/p.id;
    }
    fs::path loginHome(const Profile& p)const{return p.primary()?accountDir(p)/L"codex":store.dir(p)/L"codex";}
    fs::path browserHome(const Profile& p)const {
        return accountDir(p)/L"browser";
    }
    fs::path vault(const Profile& p)const{return accountDir(p)/L"auth.dpapi";}
    Json readState()const {
        if(!fs::exists(stateFile()))return {{"activeId","default"}};
        auto state=Json::parse(readBinary(stateFile()),nullptr,false);
        if(!state.is_object())throw std::runtime_error("Не удалось прочитать выбранный аккаунт.");
        return state;
    }
    std::string activeId()const {
        const auto state=readState();auto id=state.value("activeId",std::string("default"));
        if(id!="default"&&!validId(wide(id)))return {};
        if(state.contains("identity")&&fs::exists(home/L"auth.json")) {
            try {if(authIdentity(readBinary(home/L"auth.json"))!=state.at("identity").get<std::string>())return {};}catch(...){return {};}
        }
        return id;
    }
    bool needsRecovery()const{return fs::exists(journalFile());}
    void remove(const Profile& profile)const {
        AccountTransactionLock lock;
        if(needsRecovery())throw std::runtime_error("Сначала восстановите незавершённое переключение.");
        if(utf8(profile.id)==readState().value("activeId",std::string("default")))
            throw std::runtime_error("Сначала переключитесь на другой аккаунт.");
        const auto profilePath=profile.primary()?accountDir(profile):store.dir(profile), accountPath=accountDir(profile);
        for(const auto& path : {store.root,store.root/L"profiles",store.root/L"accounts",profilePath,accountPath,profilePath/L"codex"}) {
            const auto attrs=GetFileAttributesW(path.c_str());
            if(attrs!=INVALID_FILE_ATTRIBUTES&&(attrs&FILE_ATTRIBUTE_REPARSE_POINT))
                throw std::runtime_error("Удаление через ссылку на другую папку запрещено.");
        }
        fs::remove_all(browserHome(profile));
        fs::remove(vault(profile));
        fs::remove(profilePath/L"codex"/L"auth.json");
        if(profile.primary()){
            fs::remove(store.root/L"default-name.txt");
            writeText(store.root/L"default-removed",L"1");
        }else fs::remove(profilePath/L"name.txt");
    }
    void save(const Profile& profile,const std::string& bytes)const {
        authIdentity(bytes);writeBinary(vault(profile),protectLogin(bytes));
    }
    bool hasSaved(const Profile& profile)const{return fs::exists(vault(profile))||fs::exists(loginHome(profile)/L"auth.json");}
    std::string saved(const Profile& profile)const {
        if(fs::exists(vault(profile))) {auto bytes=protectLogin(readBinary(vault(profile)),true);authIdentity(bytes);return bytes;}
        auto bytes=readBinary(loginHome(profile)/L"auth.json");authIdentity(bytes);return bytes;
    }
    Env environment(const fs::path& dataHome)const {
        auto env=launchEnv(store,{L"default",L""});env[target::homeEnvironment]=dataHome.wstring();return env;
    }
    void prepareBank(const Profile& profile)const {
        auto bank=loginHome(profile);fs::create_directories(bank);
        if(!fs::exists(bank/L"config.toml"))writeText(bank/L"config.toml",L"cli_auth_credentials_store = \"file\"\n");
        if(hasSaved(profile))writeBinary(bank/L"auth.json",saved(profile));
    }
    Json query(const Profile& profile,const fs::path& exe,std::stop_token token={})const {
        if(utf8(profile.id)==activeId())return queryAccountAt(home,profile,exe,token);
        if(!hasSaved(profile))return {{"id",utf8(profile.id)},{"state","signedOut"},{"buckets",Json::array()}};
        prepareBank(profile);auto result=queryAccountAt(loginHome(profile),profile,exe,token);
        if(!token.stop_requested()&&fs::exists(loginHome(profile)/L"auth.json"))save(profile,readBinary(loginHome(profile)/L"auth.json"));
        return result;
    }
    void restoreJournal()const {
        const auto journal=Json::parse(readBinary(journalFile()));
        if(journal.at("hadAuth").get<bool>()) {
            auto prior=protectLogin(readBinary(store.root/L"switch-rollback.dpapi"),true);authIdentity(prior);
            writeBinary(home/L"auth.json",prior);
        }else {if(fs::exists(home/L"auth.json")&&!DeleteFileW((home/L"auth.json").c_str()))fail("Restore signed-out state");}
        writeBinary(stateFile(),journal.at("oldState").dump());
        if(!DeleteFileW(journalFile().c_str()))fail("Finish account recovery");
        DeleteFileW((store.root/L"switch-rollback.dpapi").c_str());
    }
    void recover(const std::function<void()>& close,const std::function<void()>& launch)const {
        AccountTransactionLock lock;if(!needsRecovery())return;
        close();restoreJournal();launch();
    }
    void switchTo(const Profile& profile,const std::function<void()>& close,const std::function<void()>& launch,std::stop_token token={},const std::function<void()>& committing={},const std::string* renewed=nullptr)const {
        AccountTransactionLock lock;
        if(needsRecovery())throw std::runtime_error("Восстановите предыдущее переключение кнопкой «Восстановить».");
        if(!renewed&&utf8(profile.id)==activeId()){launch();return;}
        const auto next=renewed?*renewed:saved(profile);const auto identity=authIdentity(next);
        if(token.stop_requested())throw std::runtime_error("Переключение отменено.");
        close();
        if(token.stop_requested())throw std::runtime_error("Переключение отменено. Аккаунт не изменён.");
        if(committing)committing();
        auto oldState=readState();bool hadAuth=fs::exists(home/L"auth.json");
        if(hadAuth) {
            auto previous=readBinary(home/L"auth.json");auto currentId=activeId();
            Profile current{wide(currentId),L""};
            if(currentId.empty())current=store.add(L"Аккаунт из Codex");
            save(current,previous);writeBinary(store.root/L"switch-rollback.dpapi",protectLogin(previous));
            oldState={{"activeId",utf8(current.id)},{"identity",authIdentity(previous)}};
        }
        writeBinary(journalFile(),Json({{"hadAuth",hadAuth},{"oldState",oldState},{"targetId",utf8(profile.id)}}).dump());
        try {
            writeBinary(home/L"auth.json",next);
            writeBinary(stateFile(),Json({{"activeId",utf8(profile.id)},{"identity",identity}}).dump());
            launch();
            if(!DeleteFileW(journalFile().c_str()))fail("Complete account switch");
            DeleteFileW((store.root/L"switch-rollback.dpapi").c_str());
        }catch(...) {
            auto original=std::current_exception();
            try {close();restoreJournal();}catch(...){throw std::runtime_error("Переключение прервано. Нажмите «Восстановить», чтобы вернуть предыдущий вход.");}
            try {launch();}catch(...){}
            std::rethrow_exception(original);
        }
    }
};
