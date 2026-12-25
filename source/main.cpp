
// ================================================================================
// Telegram:
// - Bot: https://t.me/imguisource_bot
// - ImGui Source: https://t.me/ImGui_Source_FIXNEY
// - shit src 🧨: https://t.me/il2cpp_src
// ================================================================================

#include "freehand.hpp"
#include <WebView2.h>
#include <wrl.h>
#include <shlwapi.h>
#include <dwmapi.h>
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Callback;
constexpr UINT resultMessage=WM_APP+10;
constexpr UINT actionMessage=WM_APP+11;
constexpr UINT progressMessage=WM_APP+12;

wstring htmlResource(HINSTANCE instance) {
    HRSRC r=FindResourceW(instance,MAKEINTRESOURCEW(101),RT_RCDATA);
    if(!r)throw std::runtime_error("Embedded UI resource missing");
    HGLOBAL data=LoadResource(instance,r);auto p=static_cast<const char*>(LockResource(data));
    return wide(std::string(p,p+SizeofResource(instance,r)));
}
struct Dashboard {
    HINSTANCE instance{};HWND window{};Store store;SharedAccounts shared;FreehandAccounts freehand;std::string target="codex",initialTarget;fs::path codex,cli,shot;
    ComPtr<ICoreWebView2Controller> controller;ComPtr<ICoreWebView2> web;ComPtr<ICoreWebView2Environment> environment;
    std::jthread worker,actionWorker;
    bool busy=false,closing=false,privateShot=false,refreshQueued=false,actionBusy=false;
    int width=820,height=480;std::string themeOverride,initialProfile;
    Json stats=Json::object();ULONGLONG lastStateTick=0;
    void send(const Json& j) {if(web&&!closing){auto s=wide(j.dump());web->PostWebMessageAsJson(s.c_str());}}
    void state() {
        lastStateTick=GetTickCount64();
        Json rows=Json::array();for(const auto&p:(target=="freehand"?freehand.load():store.load()))rows.push_back({{"id",utf8(p.id)},{"name",utf8(p.name)},{"primary",p.primary()}});
        std::string active;try{active=target=="freehand"?freehand.activeId():shared.activeId();}catch(...){}
        send({{"type","state"},{"profiles",rows},{"stats",stats},{"busy",busy},{"installed",target=="freehand"?!freehand.exe.empty():target=="codex-cli"?!cli.empty():!codex.empty()},{"target",target},{"targetLabel",target=="freehand"?"Freehand":target=="codex-cli"?"Codex CLI":"Codex"},{"installationError",target=="freehand"?freehand.detectionError:target=="codex-cli"&&cli.empty()?"Codex CLI не найден. Установите CLI или приложение Codex.":target=="codex"&&codex.empty()?"Codex не установлен.":""},{"freehandPortVerified",!freehand.exe.empty()},
            {"activeId",active},{"sharedHistory",true},{"needsRecovery",target!="freehand"&&shared.needsRecovery()},
            {"themeOverride",themeOverride},{"initialProfile",initialProfile},{"privateShot",privateShot},{"qaMode",!shot.empty()},{"actionBusy",actionBusy},{"version","2.3.1"}});
    }
    Profile profile(const std::string& id) {
        if(target=="freehand")return freehand.profile(id);
        for(const auto&p:store.load())if(utf8(p.id)==id)return p;
        throw std::runtime_error("Аккаунт не найден. Обновите список.");
    }
    void refresh(const std::string& only={}) {
        if(closing)return;
        vector<Profile> requested;
        if(!only.empty()){
            if(busy||actionBusy)throw std::runtime_error("Дождитесь завершения текущей проверки.");
            requested.push_back(profile(only));
        }
        if(target=="freehand"){
            if(actionBusy||busy){refreshQueued=true;return;}
            if(requested.empty())requested=freehand.load();
            if(worker.joinable())worker.join();busy=true;state();
            auto accounts=freehand;auto codexAccounts=shared;auto codexExe=codex.empty()?cli:codex;HWND h=window;
            worker=std::jthread([accounts,codexAccounts,codexExe,h,requested=std::move(requested)](std::stop_token stop){
                for(const auto& profile:requested){
                    if(stop.stop_requested())break;Json value;
                    try{value=accounts.queryLimits(profile,codexAccounts,codexExe,stop);}catch(const std::exception& e){value={{"id",utf8(profile.id)},{"state","error"},{"error",e.what()}};}
                    if(stop.stop_requested())break;auto* event=new Json({{"type","account"},{"data",value}});if(!PostMessageW(h,resultMessage,0,reinterpret_cast<LPARAM>(event)))delete event;
                }
                auto* done=new Json({{"type","complete"}});if(!PostMessageW(h,resultMessage,0,reinterpret_cast<LPARAM>(done)))delete done;
            });return;
        }
        auto reader=target=="codex-cli"&&codex.empty()?cli:codex;
        if(reader.empty())return;
        if(busy||actionBusy){refreshQueued=true;return;}
        if(worker.joinable())worker.join();
        auto profiles=requested.empty()?store.load():std::move(requested);
        busy=true;state();auto data=shared;auto exe=reader;HWND h=window;
        worker=std::jthread([profiles,data,exe,h](std::stop_token stop){
            for(const auto&p:profiles) {
                if(stop.stop_requested())break;
                Json j;
                try{j=data.query(p,exe,stop);}catch(const std::exception&e){j={{"id",utf8(p.id)},{"state","error"},{"error",e.what()}};}
                if(stop.stop_requested())break;
                auto* message=new Json({{"type","account"},{"data",j}});
                if(!PostMessageW(h,resultMessage,0,reinterpret_cast<LPARAM>(message)))delete message;
            }
            auto* message=new Json({{"type","complete"}});
            if(!PostMessageW(h,resultMessage,0,reinterpret_cast<LPARAM>(message)))delete message;
        });
    }
    void setTarget(const std::string& value){
        if(value!="codex"&&value!="freehand"&&value!="codex-cli")throw std::runtime_error("Неизвестное приложение.");
        if(actionBusy)throw std::runtime_error("Дождитесь завершения действия.");
        if(worker.joinable()){worker.request_stop();worker.join();}
        MSG queued{};while(PeekMessageW(&queued,window,resultMessage,resultMessage,PM_REMOVE))delete reinterpret_cast<Json*>(queued.lParam);
        target=value;busy=false;refreshQueued=false;stats=Json::object();state();refresh();
    }
    void beginFreehand(const Json& m){
        auto action=m.value("action",std::string()),request=m.value("requestId",std::string());
        if(actionBusy)throw std::runtime_error("Дождитесь завершения предыдущего действия.");
        if(freehand.exe.empty())throw std::runtime_error(freehand.detectionError);
        if(action=="recover")throw std::runtime_error("Для Freehand восстановление не требуется.");
        Profile account;if(action!="add")account=freehand.profile(m.at("id").get<std::string>());
        wstring name;if(action=="add"||action=="rename")name=validName(wide(m.at("name").get<std::string>()));
        if(actionWorker.joinable())actionWorker.join();auto accounts=freehand;HWND h=window;auto credentials=m.value("credentials",Json::object());
        if(!credentials.is_object())throw std::runtime_error("Неверные данные входа.");
        if(worker.joinable()){worker.request_stop();worker.join();}busy=false;
        actionBusy=true;state();
        actionWorker=std::jthread([accounts,h,action,request,account,name,credentials](std::stop_token stop)mutable{
            Json result={{"type","actionResult"},{"action",action},{"requestId",request},{"ok",false}};
            auto progress=[&](const char* text,bool cancellable=true){auto* event=new Json({{"type","actionProgress"},{"requestId",request},{"message",text},{"cancellable",cancellable}});if(!PostMessageW(h,progressMessage,0,reinterpret_cast<LPARAM>(event)))delete event;};
            try{
                if(action=="rename"){accounts.rename(account,name);account.name=name;}
                else if(action=="remove"){progress("Закрываем Freehand…");accounts.close(stop);progress("Удаляем аккаунт…",false);accounts.remove(account);accounts.launch();}
                else{
                    const bool current=action!="add"&&accounts.activeId()==utf8(account.id);
                    if(!current){progress("Закрываем Freehand…");accounts.close(stop);}
                    if(action=="add"){progress("Завершите вход Freehand в браузере…");account=accounts.signIn(name,credentials,stop);}
                    else if(accounts.query(account).value("state",std::string())!="ready"){
                        if(current){progress("Закрываем Freehand…");accounts.close(stop);}
                        credentials["expectedSubject"]=utf8(account.id);progress("Завершите вход Freehand в браузере…");account=accounts.signIn(account.name,credentials,stop);
                    }
                    if(stop.stop_requested())throw std::runtime_error("Действие отменено.");
                    progress("Открываем Freehand…",false);if(!current||action=="add")accounts.select(account);accounts.launch();result["switched"]=!current;
                }
                result["id"]=utf8(account.id);result["name"]=utf8(account.name);result["ok"]=true;
            }catch(const std::exception& e){result["message"]=e.what();}
            for(auto key:{"password","secret"})if(credentials.contains(key)&&credentials[key].is_string()){auto& secret=credentials[key].get_ref<std::string&>();SecureZeroMemory(secret.data(),secret.size());}credentials.clear();
            auto* event=new Json(std::move(result));if(!PostMessageW(h,actionMessage,0,reinterpret_cast<LPARAM>(event)))delete event;
        });
    }
    void beginAction(const Json& m) {
        if(target=="freehand"){beginFreehand(m);return;}
        const auto action=m.value("action",std::string());
        const auto request=m.value("requestId",std::string());
        if(actionBusy){send({{"type","actionResult"},{"action",action},{"requestId",request},{"ok",false},{"message","Дождитесь завершения предыдущего действия."}});return;}
        Profile p;
        if(action!="add"&&action!="recover")p=profile(m.at("id").get<std::string>());
        wstring name;
        if(action=="add"||action=="rename")name=validName(wide(m.at("name").get<std::string>()));
        if((action=="open"||action=="add"||action=="recover"||action=="relogin")&&(target=="codex-cli"?cli.empty():codex.empty()))throw std::runtime_error("Приложение Codex не найдено.");
        if(actionWorker.joinable())actionWorker.join();
        auto credentials=m.value("credentials",Json());
        if(!credentials.is_null()&&(!credentials.is_object()||!credentials.contains("email")||!credentials.contains("password")||!credentials["email"].is_string()||!credentials["password"].is_string()))throw std::runtime_error("Неверный формат данных входа.");
        actionBusy=true;if(worker.joinable()){worker.request_stop();worker.join();}busy=false;state();
        auto data=store;auto accounts=shared;auto exe=codex.empty()?cli:codex;auto desktopExe=codex;auto cliExe=cli;const bool useCli=target=="codex-cli";HWND h=window;
        actionWorker=std::jthread([data,accounts,exe,desktopExe,cliExe,useCli,h,action,request,p,name,credentials](std::stop_token stop) mutable {
            Json result={{"type","actionResult"},{"action",action},{"requestId",request},{"ok",false}};
            auto progress=[&](const char* message,bool cancellable=true){auto* event=new Json({{"type","actionProgress"},{"requestId",request},{"message",message},{"cancellable",cancellable}});if(!PostMessageW(h,progressMessage,0,reinterpret_cast<LPARAM>(event)))delete event;};
            bool created=false;
            try {
                auto target=p;
                if(action=="add"){target=data.add(name);created=true;}
                else if(action=="rename")data.rename(target,name);
                else if(action=="remove"){progress("Удаляем из списка…",false);accounts.remove(target);}
                result["id"]=utf8(target.id);result["name"]=utf8(action=="rename"?name:target.name);
                auto close=[&]{progress("Подготавливаем общий вход Codex…");closeCodexCli(accounts,cliExe,desktopExe,stop);if(!desktopExe.empty())closeSharedCodex(accounts,desktopExe,stop);};
                auto launch=[&]{progress(useCli?"Открываем Codex CLI…":"Открываем Codex…",false);if(useCli)launchCodexCli(accounts,cliExe);else launchSharedCodex(accounts,desktopExe);};
                if(action=="recover"){progress("Восстанавливаем вход…",false);accounts.recover(close,launch);}
                if(action=="relogin") {
                    if(accounts.needsRecovery())throw std::runtime_error("Сначала восстановите предыдущий вход.");
                    struct LoginDirectory {
                        fs::path path;
                        ~LoginDirectory(){std::error_code error;fs::remove_all(path,error);}
                    } temporary{data.root/(L"relogin-"+newId())};
                    writeText(temporary.path/L"config.toml",L"cli_auth_credentials_store = \"file\"\n");
                    progress("Выберите аккаунт и рабочее пространство в браузере…");
                    auto renewed=browserCodexLogin(accounts,temporary.path,exe,stop,accounts.browserHome(target));
                    authIdentity(renewed);
                    const bool active=accounts.activeId()==utf8(target.id);
                    if(active||accounts.hasSaved(target)){
                        auto previous=active?readBinary(accounts.home/L"auth.json"):accounts.saved(target);
                        auto identity=[](const std::string& bytes){
                            return FreehandAccounts::tokenClaims(Json::parse(bytes).at("tokens").value("id_token",std::string()));
                        };
                        auto old=identity(previous),fresh=identity(renewed);
                        auto subject=old.value("sub",std::string());
                        if(subject.empty()||fresh.value("sub",std::string())!=subject||
                           fresh.value("iss",std::string())!=old.value("iss",std::string()))
                            throw std::runtime_error("Войдите в тот же аккаунт и выберите нужное рабочее пространство.");
                    }
                    if(stop.stop_requested())throw std::runtime_error("Вход отменён.");
                    if(active)accounts.switchTo(target,close,launch,stop,[&]{progress("Обновляем вход…",false);},&renewed);
                    else accounts.save(target,renewed);
                }
                if(action=="open"||action=="add") {
                    const bool current=utf8(target.id)==accounts.activeId();
                    if(!current&&!accounts.hasSaved(target)){progress(credentials.is_object()?"Автовход… Если нужен номер, SMS или подтверждение — завершите в браузере.":"Завершите вход в браузере…");signInAccount(accounts,target,exe,stop,credentials);}
                    accounts.switchTo(target,close,launch,stop,[&]{progress("Выбираем аккаунт…",false);});
                    result["switched"]=!current;
                }
                result["ok"]=true;
            }catch(const std::exception&e){
                std::string message=stop.stop_requested()?"Действие отменено. Общие чаты и проекты не изменены.":e.what();
                if(created){result["ok"]=true;result["warning"]="Аккаунт добавлен. "+message;}
                else result["message"]=message;
            }
            if(credentials.is_object())for(auto key:{"password","secret"})if(credentials.contains(key)&&credentials[key].is_string()) {
                auto& secret=credentials[key].get_ref<std::string&>();SecureZeroMemory(secret.data(),secret.size());
            }
            credentials.clear();
            auto* message=new Json(std::move(result));
            if(!PostMessageW(h,actionMessage,0,reinterpret_cast<LPARAM>(message)))delete message;
        });
    }
    void message(const Json& m) {
        try {
            const auto action=m.value("action",std::string());
            if(action=="ready"){setTarget(initialTarget.empty()?m.value("target",codex.empty()&&!freehand.exe.empty()?std::string("freehand"):std::string("codex")):initialTarget);initialTarget.clear();}
            else if(action=="target")setTarget(m.at("target").get<std::string>());
            else if(action=="refresh")refresh();
            else if(action=="refreshProfile")refresh(m.at("id").get<std::string>());
            else if(action=="theme") {
                BOOL dark=m.value("dark",false)?TRUE:FALSE;
                DwmSetWindowAttribute(window,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
            }
            else if(action=="open"||action=="add"||action=="rename"||action=="recover"||action=="remove"||action=="relogin")beginAction(m);
            else if(action=="cancelAction"){if(actionBusy)actionWorker.request_stop();}
            else if(action=="folder") {
                auto path=target=="freehand"?freehand.home:shared.home;
                fs::create_directories(path);
                if(reinterpret_cast<INT_PTR>(ShellExecuteW(window,L"open",path.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)throw std::runtime_error("Не удалось открыть папку профиля.");
            }else if(action=="help") {
                send({{"type","help"}});
            }
        }catch(const std::exception&e){
            if(m.contains("requestId"))send({{"type","actionResult"},{"action",m.value("action",std::string())},{"requestId",m["requestId"]},{"ok",false},{"message",e.what()}});
            else send({{"type","error"},{"message",e.what()}});
        }
    }
    void capture() {
        ComPtr<IStream> stream;
        fs::create_directories(shot.parent_path());
        HRESULT hr=SHCreateStreamOnFileEx(shot.c_str(),STGM_CREATE|STGM_READWRITE|STGM_SHARE_EXCLUSIVE,FILE_ATTRIBUTE_NORMAL,TRUE,nullptr,&stream);
        if(FAILED(hr)){DestroyWindow(window);return;}
        web->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG,stream.Get(),
            Callback<ICoreWebView2CapturePreviewCompletedHandler>([this,stream](HRESULT result)->HRESULT{
                if(SUCCEEDED(result))stream->Commit(STGC_DEFAULT);
                // Close after returning to the message loop, outside the WebView callback.
                PostMessageW(window,WM_CLOSE,0,0);
                return S_OK;
            }).Get());
    }
    void setupWeb() {
        auto cache=store.root/L"ui-cache";fs::create_directories(cache);
        HRESULT hr=CreateCoreWebView2EnvironmentWithOptions(nullptr,cache.c_str(),nullptr,
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([this](HRESULT result,ICoreWebView2Environment* env)->HRESULT{
                if(FAILED(result)||!env){MessageBoxW(window,L"Необходим Microsoft Edge WebView2 Runtime. Установите его и откройте приложение повторно.",L"SCAS",MB_OK|MB_ICONERROR);PostMessageW(window,WM_CLOSE,0,0);return S_OK;}
                environment=env;
                env->CreateCoreWebView2Controller(window,Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>([this](HRESULT error,ICoreWebView2Controller* c)->HRESULT{
                    if(FAILED(error)||!c){PostMessageW(window,WM_CLOSE,0,0);return S_OK;}
                    controller=c;controller->get_CoreWebView2(&web);RECT r{};GetClientRect(window,&r);controller->put_Bounds(r);
                    ComPtr<ICoreWebView2Settings> settings;web->get_Settings(&settings);
                    settings->put_AreDefaultContextMenusEnabled(FALSE);settings->put_AreDevToolsEnabled(FALSE);settings->put_IsStatusBarEnabled(FALSE);
                    EventRegistrationToken token{};
                    web->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>([this](ICoreWebView2*,ICoreWebView2WebMessageReceivedEventArgs* e)->HRESULT{
                        LPWSTR source=nullptr;e->get_Source(&source);bool local=source&&wstring(source)==L"https://codex-switcher.local/";CoTaskMemFree(source);
                        if(!local)return S_OK;
                        LPWSTR json=nullptr;if(SUCCEEDED(e->get_WebMessageAsJson(&json))&&json){
                            auto parsed=Json::parse(utf8(json),nullptr,false);CoTaskMemFree(json);
                            if(parsed.is_object())message(parsed);
                        }return S_OK;
                    }).Get(),&token);
                    web->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>([](ICoreWebView2*,ICoreWebView2NavigationStartingEventArgs* e)->HRESULT{
                        LPWSTR uri=nullptr;e->get_Uri(&uri);if(!uri||wstring(uri)!=L"https://codex-switcher.local/")e->put_Cancel(TRUE);CoTaskMemFree(uri);return S_OK;
                    }).Get(),&token);
                    web->AddWebResourceRequestedFilter(L"https://codex-switcher.local/*",COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
                    web->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>([this](ICoreWebView2*,ICoreWebView2WebResourceRequestedEventArgs* e)->HRESULT{
                        auto html=utf8(htmlResource(instance));ComPtr<IStream> stream;
                        stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(html.data()),static_cast<UINT>(html.size())));
                        ComPtr<ICoreWebView2WebResourceResponse> response;
                        environment->CreateWebResourceResponse(stream.Get(),200,L"OK",L"Content-Type: text/html; charset=utf-8\r\nCache-Control: no-store",&response);
                        e->put_Response(response.Get());return S_OK;
                    }).Get(),&token);
                    web->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>([](ICoreWebView2*,ICoreWebView2NewWindowRequestedEventArgs* e)->HRESULT{e->put_Handled(TRUE);return S_OK;}).Get(),&token);
                    web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>([this](ICoreWebView2*,ICoreWebView2NavigationCompletedEventArgs* e)->HRESULT{
                        BOOL ok=FALSE;e->get_IsSuccess(&ok);
                        if(ok&&!shot.empty())SetTimer(window,1,1800,nullptr);return S_OK;
                    }).Get(),&token);
                    web->Navigate(L"https://codex-switcher.local/");return S_OK;
                }).Get());return S_OK;
            }).Get());
        if(FAILED(hr))throw std::runtime_error("Не удалось запустить WebView2 Runtime.");
    }
    void shutdown() {
        closing=true;if(worker.joinable()){worker.request_stop();worker.join();}
        if(actionWorker.joinable()){actionWorker.request_stop();actionWorker.join();}
        MSG msg{};while(PeekMessageW(&msg,window,resultMessage,progressMessage,PM_REMOVE))delete reinterpret_cast<Json*>(msg.lParam);
        if(controller)controller->Close();web.Reset();controller.Reset();
    }
};
LRESULT CALLBACK wndProc(HWND h,UINT m,WPARAM w,LPARAM l) {
    auto* a=reinterpret_cast<Dashboard*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(m==WM_NCCREATE){a=static_cast<Dashboard*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);a->window=h;SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(a));}
    if(!a)return DefWindowProcW(h,m,w,l);
    if(m==WM_SIZE&&a->controller){RECT r{};GetClientRect(h,&r);a->controller->put_Bounds(r);return 0;}
    if(m==WM_GETMINMAXINFO){UINT dpi=GetDpiForWindow(h);reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize={MulDiv(720,static_cast<int>(dpi),96),MulDiv(400,static_cast<int>(dpi),96)};return 0;}
    if(m==WM_DPICHANGED){auto* r=reinterpret_cast<RECT*>(l);SetWindowPos(h,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);return 0;}
    if(m==resultMessage){std::unique_ptr<Json> message(reinterpret_cast<Json*>(l));if(message->value("type",std::string())=="complete"){
        a->busy=false;if(a->refreshQueued){a->refreshQueued=false;a->refresh();}else a->state();
    }else{auto data=message->at("data");a->stats[data.at("id").get<std::string>()]=data;a->state();}return 0;}
    if(m==actionMessage){
        std::unique_ptr<Json> message(reinterpret_cast<Json*>(l));a->actionBusy=false;
        if(a->actionWorker.joinable())a->actionWorker.join();
        a->state();a->send(*message);
        if(a->refreshQueued||message->value("ok",false)){a->refreshQueued=false;a->refresh();}
        return 0;
    }
    if(m==progressMessage){std::unique_ptr<Json> message(reinterpret_cast<Json*>(l));a->send(*message);return 0;}
    if(m==WM_TIMER&&w==1){if(a->busy||GetTickCount64()-a->lastStateTick<600)return 0;KillTimer(h,1);a->capture();return 0;}
    if(m==WM_CLOSE){a->shutdown();DestroyWindow(h);return 0;}
    if(m==WM_DESTROY){if(!a->closing)a->shutdown();PostQuitMessage(0);return 0;}
    return DefWindowProcW(h,m,w,l);
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int show) {
    HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);int argc=0;auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    vector<wstring> args;for(int i=1;i<argc;++i)args.emplace_back(argv[i]);LocalFree(argv);
    auto option=[&](const wstring& key)->wstring{for(size_t i=0;i<args.size();++i)if(args[i]==key&&i+1<args.size())return args[i+1];return {};};
    auto flag=[&](const wstring& key){return std::find(args.begin(),args.end(),key)!=args.end();};
    auto errorFile=option(L"--error-report");HANDLE mutex=nullptr;int code=0;
    try {
        Store store{fs::path(knownFolder(FOLDERID_LocalAppData))/L"CodexAccountSwitch"};
        if(auto r=option(L"--data-root");!r.empty())store.root=fs::absolute(r);
        fs::path exe;try{exe=findCodex();}catch(...){}
        auto accounts=sharedAccounts(store);
        Dashboard app;app.instance=instance;app.store=store;app.shared=accounts;app.codex=exe;app.cli=findCodexCli(exe);app.freehand=FreehandAccounts(store);app.privateShot=flag(L"--private-shot");
        if(auto t=option(L"--theme");!t.empty()){
            if(t!=L"light"&&t!=L"dark")throw std::runtime_error("--theme must be light or dark");app.themeOverride=utf8(t);
        }else if(flag(L"--dark"))app.themeOverride="dark";
        app.initialTarget=utf8(option(L"--target"));
        app.initialProfile=utf8(option(L"--select-profile"));
        if(auto p=option(L"--shot");!p.empty())app.shot=fs::absolute(p);
        if(auto p=option(L"--width");!p.empty())app.width=std::clamp(std::stoi(p),720,2000);
        if(auto p=option(L"--height");!p.empty())app.height=std::clamp(std::stoi(p),400,1500);
        if(app.shot.empty()){
            mutex=CreateMutexW(nullptr,FALSE,L"Local\\CodexAccountSwitch-1");if(!mutex)fail("Create launcher lock");
            if(GetLastError()==ERROR_ALREADY_EXISTS){auto h=FindWindowW(L"CodexAccountSwitchWindow",nullptr);if(h){ShowWindow(h,SW_RESTORE);SetForegroundWindow(h);}CloseHandle(mutex);return 0;}
        }
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        WNDCLASSEXW wc{sizeof(wc)};wc.lpfnWndProc=wndProc;wc.hInstance=instance;wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(1));if(!wc.hIcon)wc.hIcon=LoadIconW(nullptr,IDI_APPLICATION);wc.hIconSm=wc.hIcon;
        wc.lpszClassName=L"CodexAccountSwitchWindow";wc.hbrBackground=static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
        if(!RegisterClassExW(&wc))fail("Register dashboard window");
        UINT dpi=GetDpiForSystem();RECT bounds{0,0,MulDiv(app.width,static_cast<int>(dpi),96),MulDiv(app.height,static_cast<int>(dpi),96)};
        DWORD style=WS_OVERLAPPEDWINDOW;AdjustWindowRectExForDpi(&bounds,style,FALSE,0,dpi);
        RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
        int width=bounds.right-bounds.left,height=bounds.bottom-bounds.top;
        const int workWidth=static_cast<int>(work.right-work.left),workHeight=static_cast<int>(work.bottom-work.top);
        if(app.shot.empty()&&workWidth>0&&workHeight>0){width=std::min(width,workWidth);height=std::min(height,workHeight);}
        int x=workWidth>0?static_cast<int>(work.left)+std::max(0,(workWidth-width)/2):CW_USEDEFAULT;
        int y=workHeight>0?static_cast<int>(work.top)+std::max(0,(workHeight-height)/2):CW_USEDEFAULT;
        HWND h=CreateWindowExW(0,wc.lpszClassName,L"SCAS",style,x,y,width,height,nullptr,nullptr,instance,&app);
        if(!h)fail("Create dashboard window");ShowWindow(h,app.shot.empty()?show:SW_SHOWNORMAL);
        // The first ShowWindow can be overridden by STARTUPINFO's SW_HIDE.
        // CapturePreview requires a visible first render, including in automated QA.
        if(!app.shot.empty())ShowWindow(h,SW_SHOW);
        UpdateWindow(h);app.setupWeb();
        MSG msg{};BOOL got;while((got=GetMessageW(&msg,nullptr,0,0))>0){TranslateMessage(&msg);DispatchMessageW(&msg);}code=got<0?1:static_cast<int>(msg.wParam);
    }catch(const std::exception&e){code=1;if(!errorFile.empty()){try{writeText(fs::absolute(errorFile),wide(e.what()));}catch(...){}}else MessageBoxW(nullptr,wide(e.what()).c_str(),L"SCAS",MB_OK|MB_ICONERROR);}
    if(mutex)CloseHandle(mutex);if(SUCCEEDED(com))CoUninitialize();return code;
}
