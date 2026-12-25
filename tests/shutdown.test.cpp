#include "freehand.hpp"
#include <iostream>
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int wmain(int argc,wchar_t**){
 if(argc>1){Sleep(60000);return 0;}
 CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
 try{
  wchar_t module[32768]{};GetModuleFileNameW(nullptr,module,32768);
  fs::path executable=module;
  Store store{fs::temp_directory_path()/(L"scas-shutdown-"+newId())};
  auto accounts=sharedAccounts(store);auto env=launchEnv(store,{L"default",L""});
  DWORD interactive=spawn(executable,{L"--worker"},env);
  DWORD server=spawn(executable,{L"app-server"},env);
  WinHandle worker(OpenProcess(SYNCHRONIZE,FALSE,interactive));
  WinHandle background(OpenProcess(SYNCHRONIZE,FALSE,server));
  closeCodexCli(accounts,executable,{});
  check(WaitForSingleObject(worker.h,0)==WAIT_OBJECT_0,"CLI was not stopped");
  check(WaitForSingleObject(background.h,0)==WAIT_TIMEOUT,"app-server was stopped");
  auto other=store.root/L"other.exe";fs::create_directories(store.root);fs::copy_file(executable,other);
  DWORD otherPid=spawn(other,{L"--worker"},env);
  WinHandle unrelated(OpenProcess(SYNCHRONIZE,FALSE,otherPid));
  bool mismatch=false;try{finishAppProcess(otherPid,executable,{} ,0);}catch(...){mismatch=true;}
  check(mismatch&&WaitForSingleObject(unrelated.h,0)==WAIT_TIMEOUT,"Path check failed");
  std::stop_source cancelled;cancelled.request_stop();
  bool stopped=false;try{finishAppProcess(otherPid,other,cancelled.get_token(),100);}catch(...){stopped=true;}
  check(stopped&&WaitForSingleObject(unrelated.h,0)==WAIT_TIMEOUT,"Cancellation failed");
  finishAppProcess(otherPid,other,{},0);
  finishAppProcess(server,executable,{},0);
  check(WaitForSingleObject(background.h,0)==WAIT_OBJECT_0,"Backend cleanup failed");
  std::cout<<"PASS: CLI automatic stop, app-server exclusion, exact path guard, cancellation and backend stop\n";
 }catch(const std::exception& e){std::cerr<<e.what();return 1;}
 CoUninitialize();return 0;
}
