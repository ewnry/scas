
// ================================================================================
// Exclusive release:
// TG Bot: t.me/imguisource_bot
// TG 1: t.me/ImGui_Source_FIXNEY (ImGui Source)
// TG 2: t.me/il2cpp_src (shit src 🧨)
// ================================================================================

#pragma once
#include "shared.hpp"
#include <wrl.h>

SharedAccounts sharedAccounts(const Store& store,const fs::path& home={},const fs::path& desktop={}) {
    return {store,home.empty()?fs::path(knownFolder(FOLDERID_Profile))/L".codex":home,
        desktop.empty()?fs::path(knownFolder(FOLDERID_RoamingAppData))/L"Codex":desktop,!home.empty()};
}
struct ComScope {
    HRESULT result=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    ~ComScope(){if(SUCCEEDED(result))CoUninitialize();}
};
struct VariantScope { VARIANT value;VariantScope(){VariantInit(&value);}~VariantScope(){VariantClear(&value);} };
vector<DWORD> sharedProcesses(const SharedAccounts& accounts,const fs::path& exe,Json* diagnostic=nullptr,bool interactiveOnly=false) {
    using Microsoft::WRL::ComPtr;
    ComScope com;
    ComPtr<IWbemLocator> locator;
    HRESULT hr=CoCreateInstance(CLSID_WbemLocator,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&locator));
    if(FAILED(hr))throw std::runtime_error("Не удалось проверить окна Codex через Windows WMI.");
    ComPtr<IWbemServices> services;BSTR name=SysAllocString(L"ROOT\\CIMV2");
    hr=locator->ConnectServer(name,nullptr,nullptr,nullptr,0,nullptr,nullptr,&services);SysFreeString(name);
    if(FAILED(hr))throw std::runtime_error("Windows WMI недоступен. Переключение не начато.");
    hr=CoSetProxyBlanket(services.Get(),RPC_C_AUTHN_WINNT,RPC_C_AUTHZ_NONE,nullptr,RPC_C_AUTHN_LEVEL_CALL,RPC_C_IMP_LEVEL_IMPERSONATE,nullptr,EOAC_NONE);
    if(FAILED(hr))throw std::runtime_error("Не удалось проверить процессы Codex.");
    ComPtr<IEnumWbemClassObject> rows;
    auto processName=exe.filename().wstring();if(processName.find(L'\'')!=wstring::npos)throw std::runtime_error("Invalid application filename");
    auto queryText=L"SELECT ProcessId,CommandLine,ExecutablePath FROM Win32_Process WHERE Name=\'"+processName+L"\'";
    BSTR language=SysAllocString(L"WQL"),query=SysAllocString(queryText.c_str());
    hr=services->ExecQuery(language,query,WBEM_FLAG_FORWARD_ONLY|WBEM_FLAG_RETURN_IMMEDIATELY,nullptr,&rows);
    SysFreeString(language);SysFreeString(query);
    if(FAILED(hr))throw std::runtime_error("Не удалось получить список процессов Codex.");
    vector<DWORD> result;
    for(;;) {
        ComPtr<IWbemClassObject> row;ULONG count=0;
        hr=rows->Next(5000,1,&row,&count);
        if(FAILED(hr)||hr==WBEM_S_TIMEDOUT)throw std::runtime_error("Проверка процессов Codex не завершилась.");
        if(!count)break;
        VariantScope path,command,id;
        row->Get(L"ExecutablePath",0,&path.value,nullptr,nullptr);row->Get(L"CommandLine",0,&command.value,nullptr,nullptr);row->Get(L"ProcessId",0,&id.value,nullptr,nullptr);
        if(path.value.vt!=VT_BSTR||command.value.vt!=VT_BSTR||_wcsicmp(path.value.bstrVal,exe.c_str())!=0)continue;
        int argc=0;auto argv=CommandLineToArgvW(command.value.bstrVal,&argc);if(!argv)continue;
        bool child=false;fs::path dataPath;
        for(int n=1;n<argc;++n) {
            wstring arg=argv[n];if(arg.starts_with(L"--type="))child=true;
            if(interactiveOnly&&(arg==L"app-server"||arg==L"login"||arg==L"--version"))child=true;
            if(arg.starts_with(L"--user-data-dir="))dataPath=arg.substr(16);
            else if(arg==L"--user-data-dir"&&n+1<argc)dataPath=argv[++n];
        }
        LocalFree(argv);if(child)continue;
        bool same=dataPath.empty()?!accounts.testPaths:_wcsicmp(fs::absolute(dataPath).lexically_normal().c_str(),fs::absolute(accounts.desktopData).lexically_normal().c_str())==0;
        if(diagnostic)diagnostic->push_back({{"pidType",id.value.vt},{"pid",id.value.ulVal},{"dataPath",utf8(dataPath.wstring())},{"expected",utf8(accounts.desktopData.wstring())},{"same",same}});
        if(same&&id.value.vt==VT_I4)result.push_back(static_cast<DWORD>(id.value.lVal));
        else if(same&&id.value.vt==VT_UI4)result.push_back(id.value.ulVal);
    }
    return result;
}
UINT quitMenuCommand(HMENU menu) {
    if(!menu)return 0;
    for(int n=0;n<GetMenuItemCount(menu);++n) {
        if(UINT nested=quitMenuCommand(GetSubMenu(menu,n)))return nested;
        wchar_t label[512]{};GetMenuStringW(menu,static_cast<UINT>(n),label,512,MF_BYPOSITION);
        wstring text=label;std::transform(text.begin(),text.end(),text.begin(),[](wchar_t c){return static_cast<wchar_t>(towupper(c));});
        if(text.find(L"CTRL+Q")!=wstring::npos){UINT command=GetMenuItemID(menu,n);if(command!=static_cast<UINT>(-1))return command;}
    }
    return 0;
}
void focusCodexWindow(HWND window) {
    DWORD current=GetCurrentThreadId(),target=GetWindowThreadProcessId(window,nullptr);
    DWORD foreground=GetWindowThreadProcessId(GetForegroundWindow(),nullptr);
    MSG message{};PeekMessageW(&message,nullptr,0,0,PM_NOREMOVE);
    BOOL attachedForeground=foreground&&foreground!=current?AttachThreadInput(current,foreground,TRUE):FALSE;
    BOOL attachedTarget=target&&target!=current&&target!=foreground?AttachThreadInput(current,target,TRUE):FALSE;
    ShowWindowAsync(window,SW_RESTORE);BringWindowToTop(window);SetForegroundWindow(window);
    if(attachedTarget)AttachThreadInput(current,target,FALSE);
    if(attachedForeground)AttachThreadInput(current,foreground,FALSE);
}
bool requestCodexQuit(DWORD pid) {
    struct Windows { DWORD pid;vector<HWND> handles; } found{pid,{}};
    EnumWindows([](HWND window,LPARAM parameter)->BOOL {
        auto& found=*reinterpret_cast<Windows*>(parameter);DWORD owner=0;GetWindowThreadProcessId(window,&owner);
        wchar_t cls[128]{};GetClassNameW(window,cls,128);
        if(owner==found.pid&&wstring(cls)==L"Chrome_WidgetWin_1")found.handles.push_back(window);
        return TRUE;
    },reinterpret_cast<LPARAM>(&found));
    std::stable_sort(found.handles.begin(),found.handles.end(),[](HWND a,HWND b){return IsWindowVisible(a)>IsWindowVisible(b);});
    for(HWND window:found.handles)if(UINT command=quitMenuCommand(GetMenu(window))){PostMessageW(window,WM_COMMAND,MAKEWPARAM(command,0),0);return true;}
    for(HWND window:found.handles) {
        focusCodexWindow(window);
        for(int n=0;n<20;++n) {
            DWORD foreground=0;GetWindowThreadProcessId(GetForegroundWindow(),&foreground);
            if(foreground==pid) {
                INPUT keys[4]{};for(auto& key:keys)key.type=INPUT_KEYBOARD;
                keys[0].ki.wVk=VK_CONTROL;keys[1].ki.wVk='Q';keys[2].ki.wVk='Q';keys[2].ki.dwFlags=KEYEVENTF_KEYUP;
                keys[3].ki.wVk=VK_CONTROL;keys[3].ki.dwFlags=KEYEVENTF_KEYUP;
                SetLastError(0);UINT inserted=SendInput(4,keys,sizeof(INPUT));
                if(inserted!=4)throw std::runtime_error("Windows не передал команду выхода Codex (код "+std::to_string(GetLastError())+", событий "+std::to_string(inserted)+"). Вход не изменён.");
                return true;
            }
            Sleep(25);focusCodexWindow(window);
        }
    }
    return false;
}
void closeSharedCodex(const SharedAccounts& accounts,const fs::path& exe,std::stop_token token={}) {
    auto processes=sharedProcesses(accounts,exe);
    auto deadline=GetTickCount64()+20000;
    for(DWORD pid:processes) {
        WinHandle process(OpenProcess(SYNCHRONIZE,FALSE,pid));
        if(!process.h){if(GetLastError()==ERROR_INVALID_PARAMETER)continue;throw std::runtime_error("Не удалось дождаться закрытия Codex. Вход не изменён.");}
        bool requested=false;
        while(WaitForSingleObject(process.h,50)==WAIT_TIMEOUT) {
            if(token.stop_requested())throw std::runtime_error("Переключение отменено. Вход не изменён.");
            if(!requested)requested=requestCodexQuit(pid);
            if(GetTickCount64()>deadline)throw std::runtime_error("Codex ещё работает. Завершите активные задачи и закройте его через «Выход», затем повторите.");
        }
    }
}
DWORD launchSharedCodex(const SharedAccounts& accounts,const fs::path& exe) {
    const auto existing=sharedProcesses(accounts,exe);
    if(!existing.empty()) {
        DWORD pid=existing.front();
        EnumWindows([](HWND window,LPARAM parameter)->BOOL {
            DWORD owner=0;GetWindowThreadProcessId(window,&owner);
            wchar_t cls[128]{};GetClassNameW(window,cls,128);
            if(owner==static_cast<DWORD>(parameter)&&wstring(cls)==L"Chrome_WidgetWin_1"){
                focusCodexWindow(window);return FALSE;
            }
            return TRUE;
        },static_cast<LPARAM>(pid));
        return pid;
    }
    auto env=accounts.environment(accounts.home);vector<wstring> args;
    if(accounts.testPaths) {
        env[target::desktopEnvironment]=accounts.desktopData.wstring();
        fs::create_directories(accounts.desktopData);args.push_back(L"--user-data-dir="+accounts.desktopData.wstring());
    }
    DWORD pid=spawn(exe,args,env);
    WinHandle process(OpenProcess(SYNCHRONIZE,FALSE,pid));
    if(process.h&&WaitForSingleObject(process.h,900)==WAIT_OBJECT_0) {
        DWORD code=1;GetExitCodeProcess(process.h,&code);
        throw std::runtime_error("Codex завершился при запуске (код "+std::to_string(code)+").");
    }
    return pid;
}

struct LoginBrowser {
    WinHandle process,job;
    void start(const Json& payload) {
        auto resource=FindResourceW(nullptr,MAKEINTRESOURCEW(102),RT_RCDATA);
        if(!resource)throw std::runtime_error("Встроенный автовход отсутствует.");
        auto resourceSize=SizeofResource(nullptr,resource);auto loaded=LoadResource(nullptr,resource);
        auto payloadBytes=static_cast<const char*>(LockResource(loaded));
        auto fingerprintResource=FindResourceW(nullptr,MAKEINTRESOURCEW(103),RT_RCDATA);
        if(!fingerprintResource)throw std::runtime_error("Отсутствует версия встроенного автовхода.");
        auto fingerprintData=static_cast<const char*>(LockResource(LoadResource(nullptr,fingerprintResource)));
        std::string fingerprint(fingerprintData,SizeofResource(nullptr,fingerprintResource));
        if(fingerprint.size()!=64||fingerprint.find_first_not_of("0123456789abcdef")!=std::string::npos)throw std::runtime_error("Повреждена версия автовхода.");
        auto runtime=fs::path(knownFolder(FOLDERID_LocalAppData))/L"SCAS"/L"runtime"/wide(fingerprint);
        auto node=runtime/L"node.exe",script=runtime/L"login-helper.cjs";
        auto marker=runtime/L"ready.txt";
        if(!fs::exists(marker)||!fs::exists(node)||!fs::exists(script)||!fs::exists(runtime/L"browser"/L"chrome-win64"/L"chrome.exe")) {
            fs::create_directories(runtime);auto archive=runtime/L"runtime.zip";
            writeBinary(archive,std::string(payloadBytes,payloadBytes+resourceSize));
            wchar_t windows[MAX_PATH]{};GetWindowsDirectoryW(windows,MAX_PATH);
            auto powershell=fs::path(windows)/L"System32"/L"WindowsPowerShell"/L"v1.0"/L"powershell.exe";
            auto literal=[](const wstring& text){wstring out=L"'";for(auto c:text){out+=c;if(c==L'\'')out+=c;}return out+L"'";};
            auto extractionScript=runtime/L"extract.ps1";
            auto command=L"$ErrorActionPreference='Stop'\r\ntry { Add-Type -AssemblyName System.IO.Compression.FileSystem; $root="+literal(runtime.wstring()+L"\\")+L"; $zip=[IO.Compression.ZipFile]::OpenRead("+literal(archive.wstring())+L"); try { foreach($entry in $zip.Entries) { $target=[IO.Path]::GetFullPath([IO.Path]::Combine($root,$entry.FullName)); if(-not $target.StartsWith($root,[StringComparison]::OrdinalIgnoreCase)){throw 'Invalid archive path'}; if($entry.Name -eq ''){[IO.Directory]::CreateDirectory($target) | Out-Null} else {[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target)) | Out-Null; [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,$target,$true)} } } finally {$zip.Dispose()} } catch { $_ | Out-String | Set-Content -LiteralPath "+literal((runtime/L"extraction-error.txt").wstring())+L"; exit 1 }";
            writeText(extractionScript,command);
            spawn(powershell,{L"-NoProfile",L"-NonInteractive",L"-ExecutionPolicy",L"Bypass",L"-File",extractionScript.wstring()},launchEnv(Store{},Profile{L"default",L""}),true,300000,true);
            if(!fs::exists(node)||!fs::exists(script)||!fs::exists(runtime/L"browser"/L"chrome-win64"/L"chrome.exe"))throw std::runtime_error("Не удалось распаковать встроенный автовход.");
            writeText(marker,L"ready");fs::remove(archive);
        }
        auto nodePath=node.c_str();
        SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};WinHandle input,output,nullOutput;
        if(!CreatePipe(&input.h,&output.h,&sa,0)||!SetHandleInformation(output.h,HANDLE_FLAG_INHERIT,0))fail("Create login input");
        nullOutput.h=CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,nullptr);
        if(nullOutput.h==INVALID_HANDLE_VALUE)fail("Create login output");
        STARTUPINFOEXW si{};si.StartupInfo.cb=sizeof(si);si.StartupInfo.dwFlags=STARTF_USESTDHANDLES|STARTF_USESHOWWINDOW;
        si.StartupInfo.wShowWindow=SW_HIDE;si.StartupInfo.hStdInput=input.h;si.StartupInfo.hStdOutput=nullOutput.h;si.StartupInfo.hStdError=nullOutput.h;
        SIZE_T bytes=0;InitializeProcThreadAttributeList(nullptr,1,0,&bytes);vector<unsigned char> attrs(bytes);
        si.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrs.data());
        if(!InitializeProcThreadAttributeList(si.lpAttributeList,1,0,&bytes))fail("Create login handles");
        HANDLE handles[]{input.h,nullOutput.h};
        if(!UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,handles,sizeof(handles),nullptr,nullptr)){
            auto err=GetLastError();DeleteProcThreadAttributeList(si.lpAttributeList);fail("Isolate login handles",err);
        }
        job.h=CreateJobObjectW(nullptr,nullptr);JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if(!job.h||!SetInformationJobObject(job.h,JobObjectExtendedLimitInformation,&limits,sizeof(limits))){DeleteProcThreadAttributeList(si.lpAttributeList);fail("Create login job");}
        auto command=quote(nodePath)+L" "+quote(script.wstring());PROCESS_INFORMATION pi{};
        BOOL ok=CreateProcessW(nodePath,command.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|CREATE_SUSPENDED|EXTENDED_STARTUPINFO_PRESENT,nullptr,script.parent_path().c_str(),&si.StartupInfo,&pi);
        auto error=GetLastError();DeleteProcThreadAttributeList(si.lpAttributeList);if(!ok)fail("Start login browser",error);
        process.h=pi.hProcess;WinHandle thread(pi.hThread);
        if(!AssignProcessToJobObject(job.h,process.h)){TerminateProcess(process.h,1);fail("Isolate login browser");}
        ResumeThread(thread.h);input.close();
        auto bytesToWrite=payload.dump();DWORD wrote=0;
        const auto success=WriteFile(output.h,bytesToWrite.data(),static_cast<DWORD>(bytesToWrite.size()),&wrote,nullptr);
        SecureZeroMemory(bytesToWrite.data(),bytesToWrite.size());output.close();
        if(!success||wrote!=bytesToWrite.size())throw std::runtime_error("Не удалось передать данные для входа.");
    }
};
std::string browserCodexLogin(const SharedAccounts& accounts,const fs::path& loginHome,const fs::path& exe,std::stop_token token,const fs::path& browserProfile,Json credentials=Json()) {
    Rpc rpc(accountReaderExe(exe),accounts.environment(loginHome),token);
    rpc.request(0,"initialize",{{"clientInfo",{{"name","codex_account_switch"},{"version","2.0.0"}}},{"capabilities",{{"experimentalApi",true}}}});
    rpc.send({{"method","initialized"}});
    auto result=rpc.request(1,"account/login/start",{{"type","chatgpt"}});
    auto url=wide(result.at("authUrl").get<std::string>());
    if(!url.starts_with(L"https://auth.openai.com/")&&!url.starts_with(L"https://chatgpt.com/"))
        throw std::runtime_error("Codex вернул неизвестный адрес входа.");
    if(!credentials.is_object())credentials=Json::object();
    struct CloseSignal {
        fs::path path;
        ~CloseSignal(){std::error_code error;fs::remove(path,error);}
    } signal{loginHome/(L"close-browser-"+newId())};
    credentials["url"]=utf8(url);
    credentials["closeFile"]=utf8(signal.path.wstring());
    credentials["browserProfile"]=utf8(browserProfile.wstring());
    LoginBrowser browser;
    browser.start(credentials);
    for(auto key:{"password","secret"})if(credentials.contains(key)&&credentials[key].is_string()){
        auto& secret=credentials[key].get_ref<std::string&>();
        SecureZeroMemory(secret.data(),secret.size());
    }
    credentials.clear();
    rpc.waitForLogin(result.at("loginId").get<std::string>(),browser.process.h);
    auto login=readBinary(loginHome/L"auth.json");
    try {
        writeText(signal.path,L"1");
        WaitForSingleObject(browser.process.h,3000);
    }catch(const std::exception&){}
    return login;
}
void signInAccount(const SharedAccounts& accounts,const Profile& profile,const fs::path& exe,std::stop_token token,Json credentials=Json()) {
    accounts.prepareBank(profile);
    accounts.save(profile,browserCodexLogin(accounts,accounts.loginHome(profile),exe,token,accounts.browserHome(profile),std::move(credentials)));
}

fs::path findCodexCli(const fs::path& desktop){
    wchar_t result[32768]{};
    auto length=SearchPathW(nullptr,L"codex.exe",nullptr,32768,result,nullptr);
    if(length>0&&length<32768&&fs::is_regular_file(result))return result;
    auto wrapperLength=SearchPathW(nullptr,L"codex.cmd",nullptr,32768,result,nullptr);
    if(wrapperLength>0&&wrapperLength<32768){
        auto prefix=fs::path(result).parent_path()/L"node_modules"/L"@openai";
        for(const auto& arch:{wstring(L"x86_64-pc-windows-msvc"),wstring(L"aarch64-pc-windows-msvc")}){
            auto legacy=prefix/L"codex"/L"vendor"/arch/L"codex"/L"codex.exe";if(fs::is_regular_file(legacy))return legacy;
            for(const auto& platform:{wstring(L"codex-win32-x64"),wstring(L"codex-win32-arm64")}){
                auto nested=prefix/L"codex"/L"node_modules"/L"@openai"/platform/L"vendor"/arch/L"codex"/L"codex.exe";if(fs::is_regular_file(nested))return nested;
                auto sibling=prefix/platform/L"vendor"/arch/L"codex"/L"codex.exe";if(fs::is_regular_file(sibling))return sibling;
            }
        }
    }
    if(!desktop.empty()){auto bundled=desktop.parent_path()/L"resources"/L"codex.exe";if(fs::is_regular_file(bundled))return bundled;}
    return {};
}
// Keep a handle to the selected process so PID reuse cannot target a replacement.
void finishAppProcess(DWORD pid,const fs::path& expectedPath,std::stop_token stop,DWORD graceMs=1500) {
    if(pid==GetCurrentProcessId())throw std::runtime_error("Нельзя завершить текущий процесс SCAS.");
    WinHandle process(OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_TERMINATE,FALSE,pid));
    if(!process.h){
        if(GetLastError()==ERROR_INVALID_PARAMETER)return;
        fail("Open application process");
    }
    if(WaitForSingleObject(process.h,0)==WAIT_OBJECT_0)return;
    wchar_t actual[32768]{};DWORD length=32768;
    if(!QueryFullProcessImageNameW(process.h,0,actual,&length))fail("Check application process");
    if(_wcsicmp(actual,expectedPath.c_str())!=0)throw std::runtime_error("Путь процесса изменился. Повторите переключение.");
    auto deadline=GetTickCount64()+graceMs;
    while(WaitForSingleObject(process.h,50)==WAIT_TIMEOUT){
        if(stop.stop_requested())throw std::runtime_error("Переключение отменено.");
        if(GetTickCount64()>=deadline){
            if(!TerminateProcess(process.h,0)&&WaitForSingleObject(process.h,0)!=WAIT_OBJECT_0)fail("Stop application process");
            if(WaitForSingleObject(process.h,5000)!=WAIT_OBJECT_0)throw std::runtime_error("Процесс не завершился. Повторите переключение.");
            return;
        }
    }
}
void closeCodexCli(const SharedAccounts& accounts,const fs::path& cli,const fs::path& desktop,std::stop_token stop={}) {
    vector<fs::path> binaries;
    if(!cli.empty())binaries.push_back(cli);
    if(!desktop.empty()){
        auto core=desktop.parent_path()/L"resources"/L"codex.exe";
        if(fs::exists(core)&&std::find(binaries.begin(),binaries.end(),core)==binaries.end())binaries.push_back(core);
    }
    for(const auto& binary:binaries){
        for(DWORD pid:sharedProcesses(accounts,binary,nullptr,true)){
            if(pid==GetCurrentProcessId())continue;
            if(stop.stop_requested())throw std::runtime_error("Переключение отменено.");
            finishAppProcess(pid,binary,stop);
        }
    }
}
DWORD launchCodexCli(const SharedAccounts& accounts,const fs::path& cli){
    if(cli.empty())throw std::runtime_error("Codex CLI не найден.");
    auto env=accounts.environment(accounts.home);auto block=envBlock(env);auto command=quote(cli.wstring());
    STARTUPINFOW startup{sizeof(startup)};startup.dwFlags=STARTF_USESHOWWINDOW;startup.wShowWindow=SW_SHOWNORMAL;
    PROCESS_INFORMATION process{};auto cwd=fs::path(knownFolder(FOLDERID_Profile));
    if(!CreateProcessW(cli.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NEW_CONSOLE|CREATE_UNICODE_ENVIRONMENT,block.data(),cwd.c_str(),&startup,&process))fail("Start Codex CLI");
    CloseHandle(process.hThread);WinHandle handle(process.hProcess);
    if(WaitForSingleObject(handle.h,500)==WAIT_OBJECT_0){DWORD code=0;GetExitCodeProcess(handle.h,&code);if(code!=0)throw std::runtime_error("Codex CLI завершился при запуске (код "+std::to_string(code)+").");}
    return process.dwProcessId;
}
