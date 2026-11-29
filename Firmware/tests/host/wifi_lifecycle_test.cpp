#include "platform.hpp"
#include <cstring>
#define private public
#include "../../components/wifi_manager/wifi_manager.hpp"
#undef private
#include "../../components/wifi_manager/wifi_manager.cpp"
using namespace watercontrol;
int main(){
 std::thread event_loop(run_events);
 WifiManagerConfig cfg;strcpy(cfg.ssid,"home");
 fail_semaphore=true;assert(!WifiManager::create(cfg));fail_semaphore=false;
 fail_register=true;assert(!WifiManager::create(cfg));fail_register=false;
 auto wifi=WifiManager::create(cfg);assert(wifi);
 assert(!WifiManager::create(cfg)); // global driver ownership remains exclusive
 assert(wifi->start_ap()==ESP_OK); // fallback APSTA owns both netifs
 block_default=true;
 std::atomic<bool> destroyed=false;
 std::thread shutdown([&]{wifi.reset();destroyed=true;});
 {
   std::unique_lock lock(phase_mutex);
   phase_cv.wait(lock,[]{return cleanup_queued;});
   // STOP has dispatched a default SDK callback AFTER owner handlers were
   // unregistered. It still retains a netif: destruction must join it too.
   assert(default_entered && default_active && !destroyed && released_netifs==0);
   allow_default=true;phase_cv.notify_all();
 }
 shutdown.join();assert(destroyed && released_netifs==2);
 block_default=false;
 // No-credentials startup and normal destruction/recreation also drain.
 cfg.ssid[0]=0;wifi=WifiManager::create(cfg);assert(wifi);wifi.reset();assert(released_netifs==3);
 // A timer that cannot start must never produce a usable but stranded owner.
 strcpy(cfg.ssid,"home");cfg.max_retries=0;
 fail_timer_start=true;
 assert(!WifiManager::create(cfg));assert(live_timers==0);
 fail_timer_start=false;
 wifi=WifiManager::create(cfg);assert(wifi && wifi->retry_timer_->active);
 auto tick=[&]{
   wifi->retry_timer_->callback(wifi->retry_timer_->arg);
   on_event_loop([]{}); // join the event posted by the real timer callback
 };
 // Resource exhaustion must not prevent either recovery path from retrying.
 fail_ap_netif=true;
 on_event_loop([&]{wifi->handle_wifi_event(WIFI_EVENT_STA_DISCONNECTED,nullptr);});
 assert(wifi->state()==WifiState::Failed && !wifi->netif_ap_);
 assert(wifi->retry_timer_->active && !wifi->wait_connected(1));
 int connections=connect_calls,ap_attempts=ap_netif_attempts;
 fail_connect=true;
 tick();
 assert(connect_calls==connections+1 && ap_netif_attempts==ap_attempts+1);
 assert(wifi->retry_timer_->active && !wifi->netif_ap_);
 fail_connect=false;fail_ap_netif=false;
 tick();
 assert(connect_calls==connections+2 && wifi->ap_active_ && wifi->netif_ap_);
 assert(wifi->state()==WifiState::Provisioning);
 ip_event_got_ip_t got_ip{};got_ip.ip_info.ip.addr=0x0101a8c0;
 on_event_loop([&]{wifi->handle_ip_event(IP_EVENT_STA_GOT_IP,&got_ip);});
 assert(wifi->state()==WifiState::Connected && wifi->wait_connected(1));
 assert(!wifi->netif_ap_ && !wifi->ap_active_ && !wifi->fallback_needed_);
 connections=connect_calls;ap_attempts=ap_netif_attempts;
 tick();assert(connect_calls==connections && ap_netif_attempts==ap_attempts);
 // Another outage must recover without having to arm a new timer.
 on_event_loop([&]{wifi->handle_wifi_event(WIFI_EVENT_STA_DISCONNECTED,nullptr);});
 assert(wifi->ap_active_ && wifi->retry_timer_->active);
 tick();assert(connect_calls==connections+1);
 on_event_loop([&]{wifi->handle_ip_event(IP_EVENT_STA_GOT_IP,&got_ip);});
 // An AP configuration error after netif allocation also recovers, and a
 // recovered STA removes the incomplete fallback interface.
 fail_ap_config=true;
 on_event_loop([&]{wifi->handle_wifi_event(WIFI_EVENT_STA_DISCONNECTED,nullptr);});
 assert(wifi->netif_ap_ && !wifi->ap_active_ && wifi->state()==WifiState::Failed);
 connections=connect_calls;
 tick();assert(connect_calls==connections+1 && wifi->retry_timer_->active);
 on_event_loop([&]{wifi->handle_ip_event(IP_EVENT_STA_GOT_IP,&got_ip);});
 assert(!wifi->netif_ap_ && wifi->state()==WifiState::Connected);
 fail_ap_config=false;
 wifi.reset();assert(live_timers==0);
 // Timer ticks between slow disconnects must not reset the initial failure
 // budget forever and prevent the AP from appearing.
 cfg.max_retries=3;
 wifi=WifiManager::create(cfg);assert(wifi);
 for(unsigned attempt=1;attempt<=cfg.max_retries;++attempt){
   on_event_loop([&]{wifi->handle_wifi_event(WIFI_EVENT_STA_DISCONNECTED,nullptr);});
   assert(wifi->retries_==attempt && !wifi->ap_active_);
   tick();
   assert(wifi->retries_==attempt && !wifi->ap_active_);
 }
 on_event_loop([&]{wifi->handle_wifi_event(WIFI_EVENT_STA_DISCONNECTED,nullptr);});
 assert(wifi->ap_active_ && wifi->fallback_needed_);
 // After fallback each tick makes ONE attempt; its failure must not start a
 // burst of max_retries scans that would disturb clients of the setup AP.
 {const unsigned before=connect_calls;
  tick();assert(wifi->retries_==cfg.max_retries && wifi->ap_active_ && connect_calls==before+1);
  on_event_loop([&]{wifi->handle_wifi_event(WIFI_EVENT_STA_DISCONNECTED,nullptr);});
  assert(connect_calls==before+1 && wifi->ap_active_);
  tick();assert(connect_calls==before+2);}
 wifi.reset();assert(live_timers==0);
 // Synchronous rejection from startup has no DISCONNECTED event to count it.
 // Initial attempt plus max_retries failures must still enable provisioning.
 cfg.max_retries=3;fail_connect=true;
 wifi=WifiManager::create(cfg);assert(wifi);
 connections=connect_calls;
 on_event_loop([&]{wifi->handle_wifi_event(WIFI_EVENT_STA_START,nullptr);});
 assert(connect_calls==connections+1 && wifi->retries_==1 && !wifi->ap_active_);
 for(unsigned failures=2;failures<=3;++failures){
   tick();assert(wifi->retries_==failures && !wifi->ap_active_);
 }
 tick();
 assert(connect_calls==connections+4 && wifi->ap_active_ && wifi->fallback_needed_);
 assert(wifi->retry_timer_->active && wifi->state()==WifiState::Provisioning);
 fail_connect=false;
 tick();
 on_event_loop([&]{wifi->handle_ip_event(IP_EVENT_STA_GOT_IP,&got_ip);});
 assert(wifi->state()==WifiState::Connected && !wifi->ap_active_);
 wifi.reset();assert(live_timers==0);
 // Busy replies preserve the budget; an accepted connect is counted only on
 // its asynchronous failure, and a separately rejected retry counts once.
 busy_connect=true;
 wifi=WifiManager::create(cfg);assert(wifi);
 on_event_loop([&]{wifi->handle_wifi_event(WIFI_EVENT_STA_START,nullptr);});
 for(unsigned i=0;i<6;++i)tick();
 assert(wifi->retries_==0 && !wifi->ap_active_);
 busy_connect=false;
 tick();assert(wifi->retries_==0);
 fail_connect=true;
 connections=connect_calls;
 on_event_loop([&]{wifi->handle_wifi_event(WIFI_EVENT_STA_DISCONNECTED,nullptr);});
 assert(connect_calls==connections+1 && wifi->retries_==2 && !wifi->ap_active_);
 tick();assert(wifi->retries_==3 && !wifi->ap_active_);
 tick();assert(wifi->ap_active_);
 fail_connect=false;
 wifi.reset();assert(live_timers==0);
 // DHCP lease expiry does not imply a radio disconnection. LOST_IP must
 // invalidate connectivity and expose recovery even with the STA associated.
 wifi=WifiManager::create(cfg);assert(wifi);
 current_sta_ip=got_ip.ip_info.ip.addr;
 on_event_loop([&]{WifiManager::event_handler(wifi.get(),IP_EVENT,IP_EVENT_STA_GOT_IP,&got_ip);});
 assert(wifi->state()==WifiState::Connected && wifi->wait_connected(1));
 current_sta_ip=0;
 on_event_loop([&]{WifiManager::event_handler(wifi.get(),IP_EVENT,IP_EVENT_STA_LOST_IP,nullptr);});
 char ip[16];wifi->ip_address(ip,sizeof(ip));
 assert(strcmp(ip,"0.0.0.0")==0 && !wifi->wait_connected(1));
 assert(wifi->state()==WifiState::Provisioning && wifi->ap_active_ && wifi->fallback_needed_);
 connections=connect_calls;
 tick();assert(connect_calls==connections+1 && wifi->retry_timer_->active);
 current_sta_ip=got_ip.ip_info.ip.addr;
 on_event_loop([&]{WifiManager::event_handler(wifi.get(),IP_EVENT,IP_EVENT_STA_GOT_IP,&got_ip);});
 assert(wifi->state()==WifiState::Connected && wifi->wait_connected(1));
 assert(!wifi->ap_active_ && !wifi->fallback_needed_);
 // A stale LOST_IP queued before DHCP recovery cannot undo the new address.
 on_event_loop([&]{WifiManager::event_handler(wifi.get(),IP_EVENT,IP_EVENT_STA_LOST_IP,nullptr);});
 wifi->ip_address(ip,sizeof(ip));
 assert(strcmp(ip,"192.168.1.1")==0 && wifi->state()==WifiState::Connected);
 assert(wifi->wait_connected(1) && !wifi->ap_active_);
 // The radio-disconnect path already cleared the IP. Its delayed LOST_IP
 // must preserve the current retries and avoid premature AP fallback.
 current_sta_ip=0;
 on_event_loop([&]{wifi->handle_wifi_event(WIFI_EVENT_STA_DISCONNECTED,nullptr);});
 assert(wifi->retries_==1 && wifi->state()==WifiState::Connecting);
 on_event_loop([&]{WifiManager::event_handler(wifi.get(),IP_EVENT,IP_EVENT_STA_LOST_IP,nullptr);});
 assert(wifi->retries_==1 && wifi->state()==WifiState::Connecting && !wifi->ap_active_);
 // OOM while enabling the AP after LOST_IP must still leave recovery armed.
 current_sta_ip=got_ip.ip_info.ip.addr;
 on_event_loop([&]{wifi->handle_ip_event(IP_EVENT_STA_GOT_IP,&got_ip);});
 current_sta_ip=0;fail_ap_netif=true;
 on_event_loop([&]{WifiManager::event_handler(wifi.get(),IP_EVENT,IP_EVENT_STA_LOST_IP,nullptr);});
 assert(wifi->state()==WifiState::Failed && !wifi->wait_connected(1));
 assert(wifi->fallback_needed_ && wifi->retry_timer_->active);
 fail_ap_netif=false;
 connections=connect_calls;
 tick();assert(wifi->state()==WifiState::Provisioning && wifi->ap_active_);
 assert(connect_calls==connections+1);
 current_sta_ip=got_ip.ip_info.ip.addr;
 on_event_loop([&]{wifi->handle_ip_event(IP_EVENT_STA_GOT_IP,&got_ip);});
 assert(wifi->state()==WifiState::Connected && !wifi->netif_ap_);
 wifi.reset();assert(live_timers==0);
 {std::lock_guard lock(queue_mutex);event_done=true;queue_cv.notify_all();}
 event_loop.join();puts("Wi-Fi teardown and AP/STA/timer recovery regressions passed");
}
