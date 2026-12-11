#pragma once
#include "shared_runtime.hpp"
struct FreehandAccounts {
 Store store;fs::path home,exe;std::string detectionError="Нужен Freehand (Unofficial Windows) из saharben/freehand-windows.";
 FreehandAccounts()=default;
 explicit FreehandAccounts(const Store& data):store(data),home(fs::path(knownFolder(FOLDERID_Profile))/L".freehand") {detect();}
 static bool isPort(const fs::path& root){
  try {return fs::is_regular_file(root/L"Freehand (Unofficial Windows).exe")&&fs::is_regular_file(root/L"resources"/L"app.asar")&&fs::is_regular_file(root/L"resources"/L"freehand"/L"freehand.exe")&&readBinary(root/L"NOTICE-UNOFFICIAL.txt").find("https://github.com/saharben/freehand-windows")!=std::string::npos&&readBinary(root/L"resources"/L"app-update.yml").find("owner: saharben")!=std::string::npos&&readBinary(root/L"resources"/L"app-update.yml").find("repo: freehand-windows")!=std::string::npos;}catch(...){return false;}
 }
 void detect(){
  vector<fs::path> roots{fs::path(knownFolder(FOLDERID_LocalAppData))/L"Programs"/L"freehand-desktop"};
  for(auto hive:{HKEY_CURRENT_USER,HKEY_LOCAL_MACHINE}){
   HKEY key{};if(RegOpenKeyExW(hive,L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall",0,KEY_READ,&key)!=ERROR_SUCCESS)continue;
   wchar_t subkey[256]{};for(DWORD i=0;;i++){DWORD chars=256;if(RegEnumKeyExW(key,i,subkey,&chars,nullptr,nullptr,nullptr,nullptr)!=ERROR_SUCCESS)break;HKEY entry{};if(RegOpenKeyExW(key,subkey,0,KEY_READ,&entry)!=ERROR_SUCCESS)continue;
    wchar_t display[512]{},location[2048]{};DWORD displayBytes=sizeof(display),locationBytes=sizeof(location);
    if(RegQueryValueExW(entry,L"DisplayName",nullptr,nullptr,reinterpret_cast<BYTE*>(display),&displayBytes)==ERROR_SUCCESS&&wstring(display).find(L"Freehand (Unofficial Windows)")!=wstring::npos&&RegQueryValueExW(entry,L"InstallLocation",nullptr,nullptr,reinterpret_cast<BYTE*>(location),&locationBytes)==ERROR_SUCCESS)roots.emplace_back(location);RegCloseKey(entry);
   }RegCloseKey(key);
  }
  for(const auto& root:roots)if(isPort(root)){exe=root/L"Freehand (Unofficial Windows).exe";detectionError.clear();break;}
 }
 fs::path authFile()const{return home/L"auth.json";}
 Json read()const {
  if(!fs::exists(authFile()))return {{"active",nullptr},{"accounts",Json::object()}};
  auto value=Json::parse(readBinary(authFile()),nullptr,false);if(!value.is_object()||!value.value("accounts",Json::object()).is_object())throw std::runtime_error("Не удалось прочитать аккаунты Freehand.");
  if(!value.contains("accounts"))value["accounts"]=Json::object();return value;
 }
 Json names()const {auto file=store.root/L"freehand-names.json";if(!fs::exists(file))return Json::object();auto value=Json::parse(readBinary(file),nullptr,false);return value.is_object()?value:Json::object();}
 std::string activeId()const {auto value=read();return value.contains("active")&&value["active"].is_string()?value["active"].get<std::string>():std::string();}
 vector<Profile> load()const {
  vector<Profile> rows;auto value=read(),labels=names();
  for(auto it=value["accounts"].begin();it!=value["accounts"].end();++it){if(!it.value().is_object())continue;auto label=labels.value(it.key(),std::string());if(label.empty())label=it.value().value("email",std::string());if(label.empty())label="Аккаунт Freehand";rows.push_back({wide(it.key()),wide(label)});}return rows;
 }
 Profile profile(const std::string& id)const {for(const auto& p:load())if(utf8(p.id)==id)return p;throw std::runtime_error("Аккаунт Freehand не найден.");}
 void rename(const Profile& profile,const wstring& name)const {auto labels=names();labels[utf8(profile.id)]=utf8(validName(name));writeBinary(store.root/L"freehand-names.json",labels.dump());}
 Json query(const Profile& profile)const {
  auto value=read();auto id=utf8(profile.id);if(!value["accounts"].contains(id))throw std::runtime_error("Аккаунт Freehand удалён.");const auto& account=value["accounts"][id];
  return {{"id",id},{"state",account.value("plan_usage",false)&&!account.value("refresh_token",std::string()).empty()?"ready":"signedOut"},{"account",{{"type","chatgpt"},{"email",account.value("email",std::string())},{"planType","unknown"}}},{"buckets",Json::array()},{"limitError","Freehand не предоставляет здесь лимиты и banked-сбросы."}};
 }
 SharedAccounts runtime()const{return {store,home,fs::path(knownFolder(FOLDERID_RoamingAppData))/L"Freehand (Unofficial Windows)",false};}
 void close(std::stop_token stop)const {
  closeSharedCodex(runtime(),exe,stop);
  auto cli=exe.parent_path()/L"resources"/L"freehand"/L"freehand.exe";
  for(int n=0;n<40;n++){if(sharedProcesses(runtime(),cli).empty())return;if(stop.stop_requested())throw std::runtime_error("Действие отменено.");Sleep(100);}
  throw std::runtime_error("Freehand ещё выполняет задачи. Закройте приложение через «Quit» и завершите CLI Freehand.");
 }
 void launch()const {launchSharedCodex(runtime(),exe);}
 void select(const Profile& profile)const {auto value=read();auto id=utf8(profile.id);if(!value["accounts"].contains(id))throw std::runtime_error("Аккаунт Freehand не найден.");value["active"]=id;writeBinary(authFile(),value.dump(1));}
 void remove(const Profile& profile)const {auto value=read();auto id=utf8(profile.id);if(value.value("active",Json())==id)throw std::runtime_error("Сначала переключитесь на другой аккаунт.");if(!value["accounts"].contains(id))throw std::runtime_error("Аккаунт Freehand не найден.");value["accounts"].erase(id);writeBinary(authFile(),value.dump(1));auto labels=names();labels.erase(id);writeBinary(store.root/L"freehand-names.json",labels.dump());}
 Profile signIn(const wstring& name,Json credentials,std::stop_token stop)const {
  credentials["target"]="freehand";credentials["home"]=utf8(home.wstring());LoginBrowser browser;browser.start(credentials);
  for(auto key:{"password","secret"})if(credentials.contains(key)&&credentials[key].is_string()){auto& secret=credentials[key].get_ref<std::string&>();SecureZeroMemory(secret.data(),secret.size());}credentials.clear();
  while(WaitForSingleObject(browser.process.h,100)==WAIT_TIMEOUT)if(stop.stop_requested())throw std::runtime_error("Вход Freehand отменён.");
  DWORD code=1;GetExitCodeProcess(browser.process.h,&code);if(code!=0)throw std::runtime_error("Вход Freehand не завершён. Повторите вход.");auto account=profile(activeId());rename(account,name);account.name=name;return account;
 }
};
