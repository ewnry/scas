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
 static Json tokenClaims(std::string token){
  auto first=token.find('.');if(first==std::string::npos)return Json::object();auto last=token.find('.',first+1);if(last==std::string::npos)return Json::object();auto value=token.substr(first+1,last-first-1);
  std::replace(value.begin(),value.end(),'-','+');std::replace(value.begin(),value.end(),'_','/');while(value.size()%4)value+='=';DWORD length=0;
  if(!CryptStringToBinaryA(value.c_str(),static_cast<DWORD>(value.size()),CRYPT_STRING_BASE64,nullptr,&length,nullptr,nullptr))return Json::object();
  std::string bytes(length,'\0');if(!CryptStringToBinaryA(value.c_str(),static_cast<DWORD>(value.size()),CRYPT_STRING_BASE64,reinterpret_cast<BYTE*>(bytes.data()),&length,nullptr,nullptr))return Json::object();
  auto claims=Json::parse(bytes,nullptr,false);return claims.is_object()?claims:Json::object();
 }
 static bool sameIdentity(const Json& first,const Json& second){
  auto subject=first.value("sub",std::string()),issuer=first.value("iss",std::string());
  if(issuer.empty()||second.value("iss",std::string())!=issuer)return false;
  const auto left=first.value("https://api.openai.com/auth",Json::object()),right=second.value("https://api.openai.com/auth",Json::object());
  if(left.is_object()&&right.is_object()){
   auto leftId=left.value("chatgpt_account_id",std::string()),rightId=right.value("chatgpt_account_id",std::string());
   if(!leftId.empty()&&!rightId.empty()&&leftId!=rightId)return false;
  }
  if(!subject.empty()&&second.value("sub",std::string())==subject)return true;
  if(first.value("email_verified",Json(false))!=true||second.value("email_verified",Json(false))!=true)return false;
  auto email=first.value("email",std::string()),other=second.value("email",std::string());
  if(email.empty()||other.empty())return false;
  std::transform(email.begin(),email.end(),email.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
  std::transform(other.begin(),other.end(),other.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
  return email==other;
 }
 Json queryLimits(const Profile& profile,const SharedAccounts& codexAccounts,const fs::path& codexExe,std::stop_token stop)const {
  auto output=query(profile);if(codexExe.empty())return output;
  auto identity=tokenClaims(read()["accounts"][utf8(profile.id)].value("id_token",std::string()));
  auto active=codexAccounts.activeId();
  for(const auto& codexProfile:store.load()){
   if(stop.stop_requested())return output;
   try{
    auto saved=utf8(codexProfile.id)==active?readBinary(codexAccounts.home/L"auth.json"):codexAccounts.saved(codexProfile);
    auto credentials=Json::parse(saved);auto claims=tokenClaims(credentials.at("tokens").value("id_token",std::string()));
    if(!sameIdentity(identity,claims))continue;
    auto limits=codexAccounts.query(codexProfile,codexExe,stop);
    if(limits.value("state",std::string())!="ready")continue;
    output["buckets"]=limits.value("buckets",Json::array());output["resetCredits"]=limits.value("resetCredits",Json::object());output["account"]["planType"]=limits.value("account",Json::object()).value("planType",Json("unknown"));
    if(limits.contains("updatedAt"))output["updatedAt"]=limits["updatedAt"];
    if(limits.contains("limitError"))output["limitError"]=limits["limitError"];else output.erase("limitError");
    output["limitsSource"]="sharedAccount";return output;
   }catch(...){if(stop.stop_requested())return output;}
  }
  output["limitError"]="Чтобы видеть общие лимиты, войдите в этот же аккаунт в режиме Codex.";return output;
 }
 SharedAccounts runtime()const{return {store,home,fs::path(knownFolder(FOLDERID_RoamingAppData))/L"Freehand (Unofficial Windows)",false};}
 void close(std::stop_token stop)const {
  auto accounts=runtime();
  auto windows=sharedProcesses(accounts,exe);
  for(DWORD pid:windows){
   if(stop.stop_requested())throw std::runtime_error("Действие отменено.");
   requestCodexQuit(pid);
  }
  auto backend=exe.parent_path()/L"resources"/L"freehand"/L"freehand.exe";
  for(DWORD pid:sharedProcesses(accounts,backend))finishAppProcess(pid,backend,stop,3000);
  for(DWORD pid:windows)finishAppProcess(pid,exe,stop,3000);
  if(!sharedProcesses(accounts,backend).empty()||!sharedProcesses(accounts,exe).empty())
   throw std::runtime_error("Freehand снова запустился. Повторите переключение.");
 }
 void launch()const {launchSharedCodex(runtime(),exe);}
 void select(const Profile& profile)const {auto value=read();auto id=utf8(profile.id);if(!value["accounts"].contains(id))throw std::runtime_error("Аккаунт Freehand не найден.");value["active"]=id;writeBinary(authFile(),value.dump(1));}
 void remove(const Profile& profile)const {auto value=read();auto id=utf8(profile.id);if(value.value("active",Json())==id)throw std::runtime_error("Сначала переключитесь на другой аккаунт.");if(!value["accounts"].contains(id))throw std::runtime_error("Аккаунт Freehand не найден.");value["accounts"].erase(id);writeBinary(authFile(),value.dump(1));auto labels=names();labels.erase(id);writeBinary(store.root/L"freehand-names.json",labels.dump());}
 Profile waitForLoginReceipt(const fs::path& receiptFile,HANDLE process,const wstring& name,std::stop_token stop)const {
  for(;;){
   if(fs::exists(receiptFile)){
    auto result=Json::parse(readBinary(receiptFile));
    if(result.value("status",std::string())=="error")throw std::runtime_error(result.value("message",std::string("Вход Freehand не завершён.")));
    if(result.value("status",std::string())=="complete"){
     auto subject=result.at("subject").get<std::string>();
     auto saved=read();if(!saved["accounts"].contains(subject)||saved["accounts"][subject].value("refresh_token",std::string()).empty())throw std::runtime_error("Вход Freehand не сохранился.");
     auto account=profile(subject);rename(account,name);account.name=name;return account;
    }
   }
   if(stop.stop_requested())throw std::runtime_error("Вход Freehand отменён.");
   if(WaitForSingleObject(process,100)==WAIT_OBJECT_0){if(fs::exists(receiptFile))continue;throw std::runtime_error("Вход Freehand не завершён. Повторите вход.");}
  }
 }
 Profile signIn(const wstring& name,Json credentials,std::stop_token stop)const {
  struct Receipt {fs::path file;~Receipt(){std::error_code error;fs::remove(file,error);}} receipt{store.root/(L"freehand-login-"+newId()+L".json")};
  credentials["target"]="freehand";credentials["home"]=utf8(home.wstring());credentials["resultPath"]=utf8(receipt.file.wstring());LoginBrowser browser;browser.start(credentials);
  for(auto key:{"password","secret"})if(credentials.contains(key)&&credentials[key].is_string()){auto& secret=credentials[key].get_ref<std::string&>();SecureZeroMemory(secret.data(),secret.size());}credentials.clear();
  return waitForLoginReceipt(receipt.file,browser.process.h,name,stop);
 }
};
