#include "freehand.hpp"
#include <iostream>
void check(bool value,const char* text){if(!value)throw std::runtime_error(text);}
int main(){CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);try{
 auto root=fs::temp_directory_path()/(L"scas-complete-"+newId());Store store{root/L"scas"};FreehandAccounts freehand(store);freehand.home=root/L"home";
 writeBinary(freehand.authFile(),Json({{"active","user-test"},{"accounts",{{"user-test",{{"subject","user-test"},{"email","test@example.test"},{"refresh_token","test-refresh-only"},{"plan_usage",true}}}}}}).dump());
 auto receipt=root/L"complete.json";writeBinary(receipt,Json({{"status","complete"},{"subject","user-test"}}).dump());
 WinHandle stillRunning(CreateEventW(nullptr,TRUE,FALSE,nullptr));auto start=GetTickCount64();auto result=freehand.waitForLoginReceipt(receipt,stillRunning.h,L"Saved",{});
 check(result.id==L"user-test","Wrong account");check(GetTickCount64()-start<1000,"Waited for helper exit");check(WaitForSingleObject(stillRunning.h,0)==WAIT_TIMEOUT,"Helper must still be running");
 Json first={{"iss","https://auth.openai.com"},{"sub","pairwise-freehand"},{"email","test@example.test"},{"email_verified",true}},second={{"iss","https://auth.openai.com"},{"sub","codex-user"},{"email","TEST@example.test"},{"email_verified",true}};
 check(FreehandAccounts::sameIdentity(first,second),"Verified email mapping failed");second["email_verified"]=false;check(!FreehandAccounts::sameIdentity(first,second),"Unverified email accepted");second["email_verified"]=true;second["email"]="other@example.test";check(!FreehandAccounts::sameIdentity(first,second),"Other user matched");second["sub"]=first["sub"];second["iss"]="https://other.invalid";check(!FreehandAccounts::sameIdentity(first,second),"Other issuer accepted");
 auto desktop=findCodex();auto cli=findCodexCli(desktop);check(!cli.empty()&&fs::is_regular_file(cli),"Installed CLI missing");check(accountReaderExe(cli)==cli,"CLI-only reader failed");auto accounts=sharedAccounts(store);auto env=accounts.environment(accounts.home);check(env[target::homeEnvironment]==accounts.home.wstring(),"CLI auth home differs");try{requireIdleCodexCli(accounts,cli,desktop);}catch(const std::exception& e){check(std::string(e.what()).find("CLI")!=std::string::npos,"Unexpected CLI guard error");std::cout<<"Live CLI tasks correctly protected; ";}
 std::cout<<"PASS: completion acknowledged while helper remains alive; verified identity matching; CLI discovery, shared auth home and live CLI task guard\n";
 }catch(const std::exception&e){std::cerr<<e.what();return 1;}CoUninitialize();}
