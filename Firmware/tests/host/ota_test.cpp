#include "fake.hpp"
#include <cassert>
#define private public
#include "../../components/ota_update/ota_update.hpp"
#undef private
#include "../../components/ota_update/ota_update.cpp"
using namespace watercontrol;
int main(){

 char ver[32],url[160];
 assert(manifest::parse(R"({"extra":"version","url":"http:\/\/host/a.bin","version":"1.2.3"})",ver,sizeof(ver),url,sizeof(url)));
 assert(std::string(url)=="http://host/a.bin" && std::string(ver)=="1.2.3");
 assert(!manifest::parse(R"({"version":"1","version":"2","url":"http://h/x"})",ver,sizeof(ver),url,sizeof(url)));
 assert(!manifest::parse(R"({"version":"1","url":"http://h/x"}garbage)",ver,sizeof(ver),url,sizeof(url)));
 assert(!manifest::parse(R"({"version":"1","url":"http://h/\u0000"})",ver,sizeof(ver),url,sizeof(url)));
 OtaConfig config; config.reboot_on_success=false;strcpy(config.manifest_url,"http://host/m.json");
 OtaConfig invalid=config;memset(invalid.manifest_url,'x',sizeof(invalid.manifest_url));
 assert(!OtaUpdater::create(invalid));invalid=config;invalid.http_timeout_ms=0;assert(!OtaUpdater::create(invalid));
 auto ota=OtaUpdater::create(config);
 // An already-buffered HTTP body still must be consumed.
 assert(ota->fetch_manifest()==ESP_OK); assert(ota->update_available());
 const int cleaned=fake_http_cleanups;
 fake_http_read_limit=3;assert(ota->fetch_manifest()==ESP_OK);assert(fake_http_cleanups==cleaned+1);
 fake_http_chunked=true;assert(ota->fetch_manifest()==ESP_OK);fake_http_chunked=false;fake_http_read_limit=512;
 fake_status=500;assert(ota->fetch_manifest()==ESP_ERR_INVALID_RESPONSE);fake_status=200;
 fake_body=std::string(600,'x');assert(ota->fetch_manifest()==ESP_ERR_INVALID_RESPONSE);
 fake_body=R"({"version":"1.1.0","url":"http://host/fw.bin"})";
 // In-flight manifest + URL + CHECK must preserve the download reservation.
 fake_http_hook=[&]{assert(ota->start_from_url("http://host/fw.bin")==ESP_OK);assert(ota->check_manifest()==ESP_OK);};
 assert(ota->fetch_manifest()==ESP_OK);fake_http_hook={};
 assert(ota->work_pending_ && ota->check_pending_ && ota->session_busy_);
 int waits=0;fake_wait=[&]{if(++waits==2)ota->running_=false;};ota->task_main();fake_wait={};ota->running_=true;
 // The worker releases its session after a download without automatic restart;
 // the staged-image state independently forbids erasing that boot partition.
 assert(fake_downloads==1 && ota->state()==OtaState::ReadyToReboot && !ota->session_busy_);
 assert(ota->start_from_url("http://host/another.bin")==ESP_ERR_INVALID_STATE);
 assert(ota->push_begin(4)==ESP_ERR_INVALID_STATE);
 assert(ota->snapshot().state==OtaState::ReadyToReboot && ota->snapshot().progress==100);
 ota.reset();ota=OtaUpdater::create(config);
 // Push stays reserved until explicit reboot; manifest cannot hide download.
 assert(ota->push_begin(4)==ESP_OK);assert(ota->fetch_manifest()==ESP_ERR_INVALID_STATE);
 assert(ota->state()==OtaState::Downloading);assert(ota->push_write("abcd",4)==ESP_OK);
 assert(ota->push_finish()==ESP_OK);assert(fake_restarts==0);
 assert(ota->start_from_url("http://host/fw.bin")==ESP_ERR_INVALID_STATE);
 bool safe=false;ota->set_reboot_guard([](void* c){return *static_cast<bool*>(c);},&safe);
 assert(ota->request_reboot()==ESP_OK);fake_ticks+=2000;ota->process_reboot();assert(fake_restarts==0);
 safe=true;try{ota->process_reboot();assert(false);}catch(Restart&){}assert(fake_restarts==1);
 ota.reset();ota=OtaUpdater::create(config);
 fake_image=ESP_OTA_IMG_PENDING_VERIFY;ota->rollback_and_reboot();
 assert(ota->confirm_running_image()==ESP_OK);fake_ticks+=2000;ota->process_reboot();
 assert(fake_image==ESP_OTA_IMG_VALID && fake_restarts==1 && !ota->session_busy_);
 assert(ota->push_begin(4)==ESP_OK);assert(ota->push_write("ab",2)==ESP_OK);
 assert(ota->push_finish()==ESP_ERR_INVALID_SIZE);assert(!ota->session_busy_);
 // The earlier staged push had moved boot to ota_1: a failed upload restores it.
 assert(fake_boot==&fake_running);
 // With boot already on the running image, failures must not rewrite otadata:
 // that would put the good firmware back into pending verify.
 {const int sets=fake_boot_sets;
  assert(ota->push_begin(4)==ESP_OK);assert(ota->push_write("ab",2)==ESP_OK);
  assert(ota->push_finish()==ESP_ERR_INVALID_SIZE);
  assert(ota->push_begin(4)==ESP_OK);ota->push_abort();
  assert(fake_boot_sets==sets && fake_boot==&fake_running);}
 assert(ota->push_begin(fake_next.size+1)==ESP_ERR_INVALID_SIZE);

 ota.reset();ota=OtaUpdater::create(config);fake_download_fail=true;
 assert(ota->start_from_url("http://host/fw.bin")==ESP_OK);assert(ota->check_manifest()==ESP_OK);
 waits=0;fake_wait=[&]{if(++waits==3)ota->running_=false;};ota->task_main();fake_wait={};ota->running_=true;
 assert(!ota->session_busy_ && !ota->check_pending_ && ota->state()==OtaState::Idle);
 fake_download_fail=false;
 // A manifest in flight cannot overwrite a push that finishes during its read.
 fake_http_hook=[&]{assert(ota->push_begin(4)==ESP_OK);assert(ota->push_write("abcd",4)==ESP_OK);assert(ota->push_finish()==ESP_OK);};
 assert(ota->fetch_manifest()==ESP_OK);fake_http_hook={};assert(ota->state()==OtaState::ReadyToReboot);

 // A generic restart request must never mark an unverified firmware healthy.
 ota.reset();ota=OtaUpdater::create(config);fake_image=ESP_OTA_IMG_PENDING_VERIFY;
 assert(ota->request_reboot()==ESP_ERR_INVALID_STATE);
 assert(fake_image==ESP_OTA_IMG_PENDING_VERIFY && !ota->session_busy_);
 fake_image=ESP_OTA_IMG_VALID;
 // Cancel callbacks can reenter the component without a self-deadlock.
 int cancelled=0;
 struct Context {OtaUpdater* ota;int* cancelled;} context{ota.get(),&cancelled};
 ota->set_reboot_guard([](void* p){return static_cast<Context*>(p)->ota->state()==OtaState::Failed;},&context,
   [](void* p){auto& c=*static_cast<Context*>(p);(void)c.ota->snapshot();++*c.cancelled;});
 assert(ota->request_reboot()==ESP_OK);fake_ticks+=60001;ota->process_reboot();
 assert(cancelled==1 && ota->reboot_deferred_ && !ota->session_busy_);
 assert(ota->start_from_url("http://host/fw.bin")==ESP_ERR_INVALID_STATE);
 // Cancellation in the guard itself invalidates a granted reservation.
 ota.reset();ota=OtaUpdater::create(config);context.ota=ota.get();fake_image=ESP_OTA_IMG_PENDING_VERIFY;
 ota->set_reboot_guard([](void* p){auto* o=static_cast<Context*>(p)->ota;assert(o->confirm_running_image()==ESP_OK);return true;},&context,
   [](void* p){auto& c=*static_cast<Context*>(p);(void)c.ota->state();++*c.cancelled;});
 ota->rollback_and_reboot();fake_ticks+=2000;ota->process_reboot();assert(cancelled==2);
 assert(!ota->session_busy_ && !ota->rollback_pending_);
 // Cooperative shutdown also aborts a transfer whose final perform succeeded.
 const int aborted=fake_https_aborts,finished=fake_https_finishes;
 fake_https_perform_hook=[&]{ota->running_=false;};assert(ota->download("http://host/fw.bin")!=ESP_OK);
 fake_https_perform_hook={};ota->running_=true;
 assert(fake_https_aborts==aborted+1 && fake_https_finishes==finished);
 assert(ota->start_from_url("http://host/fw.bin\n")==ESP_ERR_INVALID_ARG);
 // The final application barrier may revoke an earlier granted guard. Keep
 // intent, release the reservation, and perform exactly one later reset.
 ota.reset();ota=OtaUpdater::create(config);
 struct CommitContext {bool allow=false;int attempts=0;int cancels=0;} commit_context;
 ota->set_reboot_guard([](void*){return true;},&commit_context,
   [](void* p){++static_cast<CommitContext*>(p)->cancels;},
   [](bool rollback,void* p)->esp_err_t{auto& c=*static_cast<CommitContext*>(p);assert(!rollback);++c.attempts;
      if(!c.allow)return ESP_ERR_INVALID_STATE;esp_restart();return ESP_FAIL;});
 assert(ota->request_reboot()==ESP_OK);fake_ticks+=2000;ota->process_reboot();
 assert(commit_context.attempts==1 && commit_context.cancels==1 && ota->reboot_pending_);
 commit_context.allow=true;const int restarts=fake_restarts;
 try{ota->process_reboot();assert(false);}catch(Restart&){}
 assert(fake_restarts==restarts+1 && commit_context.attempts==2);
 puts("OTA regression scenarios passed");
}
