
// ================================================================================
// Release channel: t.me/ImGui_Source_FIXNEY (ImGui Source)
// Second channel: t.me/il2cpp_src (shit src 🧨)
// Telegram bot: t.me/imguisource_bot
// ================================================================================

#pragma once
#include "core.hpp"
#include <json.hpp>
#include <stop_token>
#include <thread>
#include <chrono>
using Json = nlohmann::json;

struct WinHandle {
    HANDLE h=nullptr;
    WinHandle()=default; explicit WinHandle(HANDLE value):h(value){}
    ~WinHandle(){close();}
    WinHandle(const WinHandle&)=delete; WinHandle& operator=(const WinHandle&)=delete;
    void close(){if(h&&h!=INVALID_HANDLE_VALUE)CloseHandle(h);h=nullptr;}
};
struct Rpc {
    WinHandle process,input,output,job;
    std::string pending;
    vector<Json> notifications;
    std::stop_token stop;
    Rpc(const fs::path& core,const Env& environment,std::stop_token token):stop(token) {
        SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
        WinHandle childIn,childOut,error;
        if(!CreatePipe(&childIn.h,&input.h,&sa,0)||!CreatePipe(&output.h,&childOut.h,&sa,0))fail("Create app-server pipes");
        if(!SetHandleInformation(input.h,HANDLE_FLAG_INHERIT,0)||!SetHandleInformation(output.h,HANDLE_FLAG_INHERIT,0))fail("Isolate pipe handles");
        error.h=CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,nullptr);
        if(error.h==INVALID_HANDLE_VALUE)fail("Open null stderr");
        STARTUPINFOEXW si{};si.StartupInfo.cb=sizeof(si);si.StartupInfo.dwFlags=STARTF_USESTDHANDLES|STARTF_USESHOWWINDOW;
        si.StartupInfo.wShowWindow=SW_HIDE;si.StartupInfo.hStdInput=childIn.h;si.StartupInfo.hStdOutput=childOut.h;si.StartupInfo.hStdError=error.h;
        SIZE_T bytes=0;InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
        vector<unsigned char> attributes(bytes);si.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
        if(!InitializeProcThreadAttributeList(si.lpAttributeList,1,0,&bytes))fail("Initialize handle list");
        HANDLE handles[]{childIn.h,childOut.h,error.h};
        if(!UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,handles,sizeof(handles),nullptr,nullptr)) {
            DWORD e=GetLastError();DeleteProcThreadAttributeList(si.lpAttributeList);fail("Set inherited handle list",e);
        }
        job.h=CreateJobObjectW(nullptr,nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if(!job.h||!SetInformationJobObject(job.h,JobObjectExtendedLimitInformation,&limits,sizeof(limits))) {
            DWORD e=GetLastError();DeleteProcThreadAttributeList(si.lpAttributeList);fail("Create app-server job",e);
        }
        auto block=envBlock(environment);
        wstring command=quote(core.wstring())+L" app-server --listen stdio://";
        PROCESS_INFORMATION pi{};
        BOOL ok=CreateProcessW(core.c_str(),command.data(),nullptr,nullptr,TRUE,
            CREATE_UNICODE_ENVIRONMENT|CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT|CREATE_SUSPENDED,
            block.data(),core.parent_path().c_str(),&si.StartupInfo,&pi);
        DWORD errorCode=GetLastError();DeleteProcThreadAttributeList(si.lpAttributeList);
        if(!ok)fail("Start account reader",errorCode);
        process.h=pi.hProcess;WinHandle thread(pi.hThread);
        if(!AssignProcessToJobObject(job.h,process.h)){errorCode=GetLastError();TerminateProcess(process.h,1);fail("Assign reader job",errorCode);}
        if(ResumeThread(thread.h)==static_cast<DWORD>(-1))fail("Start reader thread");
    }
    ~Rpc(){input.close();if(process.h)WaitForSingleObject(process.h,200);job.close();}
    void send(const Json& j) {
        std::string s=j.dump()+"\n";DWORD n=0;
        if(!WriteFile(input.h,s.data(),static_cast<DWORD>(s.size()),&n,nullptr)||n!=s.size())throw std::runtime_error("Codex account reader pipe closed");
    }
    Json readOne(std::chrono::steady_clock::time_point deadline,HANDLE browser=nullptr) {
        for(;;) {
            if(stop.stop_requested())throw std::runtime_error("Cancelled");
            size_t pos;
            while((pos=pending.find('\n'))!=std::string::npos) {
                auto line=pending.substr(0,pos);pending.erase(0,pos+1);
                auto j=Json::parse(line,nullptr,false);if(j.is_discarded())continue;
                return j;
            }
            if(std::chrono::steady_clock::now()>deadline)throw std::runtime_error("Codex не ответил вовремя. Нажмите «Обновить» ещё раз.");
            DWORD available=0;
            if(!PeekNamedPipe(output.h,nullptr,0,nullptr,&available,nullptr))throw std::runtime_error("Codex account reader stopped");
            if(available) {
                char buffer[16384];DWORD got=0;
                if(!ReadFile(output.h,buffer,std::min(available,static_cast<DWORD>(sizeof(buffer))),&got,nullptr)||!got)throw std::runtime_error("Cannot read Codex response");
                pending.append(buffer,got);if(pending.size()>4*1024*1024)throw std::runtime_error("Codex response exceeds size limit");
            } else {
                if(browser&&WaitForSingleObject(browser,0)==WAIT_OBJECT_0)throw std::runtime_error("Окно входа закрыто.");
                if(WaitForSingleObject(process.h,0)==WAIT_OBJECT_0)throw std::runtime_error("Codex account reader exited");
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
        }
    }
    Json request(int id,const std::string& method,Json params=nullptr) {
        Json req={{"id",id},{"method",method}};if(!params.is_null())req["params"]=params;send(req);
        auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(22);
        for(;;) {
            auto j=readOne(deadline);
            if(j.contains("id")&&j["id"].is_number_integer()&&j["id"].get<int>()==id) {
                if(j.contains("error"))throw std::runtime_error(j["error"].value("message",std::string("Codex request failed")));
                return j.value("result",Json::object());
            }
            if(j.contains("id")&&j.contains("method"))send({{"id",j["id"]},{"error",{{"code",-32601},{"message","Account reader does not handle this request"}}}});
            else notifications.push_back(std::move(j));
        }
    }
    void waitForLogin(const std::string& loginId,HANDLE browser=nullptr) {
        auto deadline=std::chrono::steady_clock::time_point::max();
        for(;;) {
            Json event;
            if(!notifications.empty()){event=std::move(notifications.front());notifications.erase(notifications.begin());}
            else event=readOne(deadline,browser);
            if(event.value("method",std::string())=="account/login/completed") {
                const auto& params=event.at("params");
                if(params.value("loginId",std::string())!=loginId)continue;
                if(!params.value("success",false))throw std::runtime_error("Вход не завершён. Попробуйте ещё раз.");
                return;
            }
            if(event.contains("id")&&event.contains("method"))send({{"id",event["id"]},{"error",{{"code",-32601},{"message","Unsupported login request"}}}});
        }
    }
};
Json fields(const Json& j,std::initializer_list<const char*> keys) {
    Json out=Json::object();if(j.is_object())for(auto key:keys)if(j.contains(key))out[key]=j[key];return out;
}
Json cleanBucket(const Json& bucket) {
    Json out=fields(bucket,{"limitId","limitName","planType","rateLimitReachedType"});
    for(auto key:{"primary","secondary"})out[key]=fields(bucket.value(key,Json()),{"usedPercent","windowDurationMins","resetsAt"});
    out["credits"]=fields(bucket.value("credits",Json()),{"hasCredits","unlimited","balance"});
    return out;
}
fs::path accountReaderExe(const fs::path& executable){
    auto bundled=executable.parent_path()/L"resources"/L"codex.exe";
    if(fs::is_regular_file(bundled))return bundled;
    if(executable.filename()==L"codex.exe"&&fs::is_regular_file(executable))return executable;
    throw std::runtime_error("Codex app-server не найден.");
}
Json queryAccountAt(const fs::path& home,const Profile& profile,const fs::path& desktop,std::stop_token token={}) {
    Json out={{"id",utf8(profile.id)},{"state","signedOut"},{"buckets",Json::array()}};
    // New profiles have no credentials until the user signs in inside Codex.
    if(!fs::exists(home/L"auth.json"))return out;
    fs::path core=accountReaderExe(desktop);
    if(!fs::exists(core))throw std::runtime_error("Исполняемый файл Codex app-server не найден.");
    auto env=launchEnv(Store{},Profile{L"default",L""});env[target::homeEnvironment]=home.wstring();
    Rpc rpc(core,env,token);
    rpc.request(0,"initialize",{{"clientInfo",{{"name","codex_account_switch"},{"title","Codex Account Switch"},{"version","2.0.0"}}},{"capabilities",{{"experimentalApi",true}}}});
    rpc.send({{"method","initialized"}});
    auto info=rpc.request(1,"account/read",{{"refreshToken",false}});
    auto account=info.value("account",Json());
    out["updatedAt"]=std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    if(account.is_null())return out;
    out["state"]="ready";out["account"]=fields(account,{"type","email","planType","workspaceName"});
    if(account.value("type",std::string())!="chatgpt") {out["limitError"]="Для этого типа входа лимиты ChatGPT недоступны.";return out;}
    try {
        auto limits=rpc.request(2,"account/rateLimits/read");
        out["resetCredits"]=fields(limits.value("rateLimitResetCredits",Json()),{"availableCount"});
        if(limits.contains("rateLimitsByLimitId")&&limits["rateLimitsByLimitId"].is_object()&&!limits["rateLimitsByLimitId"].empty()) {
            for(auto it=limits["rateLimitsByLimitId"].begin();it!=limits["rateLimitsByLimitId"].end();++it) {
                if(!it.value().is_object())continue;
                auto bucket=cleanBucket(it.value());if(!bucket.contains("limitId"))bucket["limitId"]=it.key();out["buckets"].push_back(bucket);
            }
        }else if(limits.contains("rateLimits")&&limits["rateLimits"].is_object())out["buckets"].push_back(cleanBucket(limits["rateLimits"]));
        Json plan;
        for(const auto& bucket:out["buckets"]) {
            const auto candidate=bucket.value("planType",Json());
            if(!candidate.is_string()||candidate=="unknown"||candidate=="")continue;
            if(plan.is_null())plan=candidate;
            if(bucket.value("limitId",Json())=="codex"){plan=candidate;break;}
        }
        const auto accountPlan=account.value("planType",Json());
        const bool workspacePlan=accountPlan.is_string()&&(
            accountPlan=="team"||accountPlan=="business"||accountPlan=="enterprise"||
            accountPlan.get<std::string>().find("business")!=std::string::npos||
            accountPlan.get<std::string>().find("enterprise")!=std::string::npos);
        if(!plan.is_null()&&!workspacePlan)out["account"]["planType"]=plan;
    }catch(const std::exception& e){out["limitError"]=e.what();}
    return out;
}
