#pragma once
#include <atomic>
#include <cassert>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>
using esp_err_t=int;
constexpr int ESP_OK=0,ESP_FAIL=-1,ESP_ERR_NO_MEM=1,ESP_ERR_INVALID_STATE=2;
constexpr int ESP_ERR_WIFI_STATE=3;
inline const char* esp_err_to_name(int){return "fake";}
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
#define ESP_ERROR_CHECK(x) assert((x)==ESP_OK)
using TickType_t=uint32_t;using EventBits_t=uint32_t;
constexpr TickType_t portMAX_DELAY=0xffffffff;
constexpr int pdFALSE=0;
#define pdMS_TO_TICKS(x) (x)
#define BIT0 1
#define BIT1 2
inline bool fail_semaphore=false;
namespace watercontrol::raii {
class Mutex {mutable std::mutex m_;public:bool valid()const{return true;}void lock()const{m_.lock();}void unlock()const{m_.unlock();}};
class Lock {const Mutex& m_;public:Lock(const Mutex& m):m_(m){m_.lock();}~Lock(){m_.unlock();}};
class BinarySemaphore {mutable std::mutex m_;mutable std::condition_variable cv_;mutable bool ready_=false;bool valid_=!fail_semaphore;
public:bool valid()const{return valid_;}void give()const{std::lock_guard lock(m_);ready_=true;cv_.notify_all();}
bool take(TickType_t)const{std::unique_lock lock(m_);cv_.wait(lock,[&]{return ready_;});ready_=false;return true;}};
}
struct Group {EventBits_t bits=0;};using EventGroupHandle_t=Group*;
inline auto xEventGroupCreate(){return new Group;}
inline void vEventGroupDelete(Group* p){delete p;}
inline void xEventGroupSetBits(Group* p,EventBits_t b){p->bits|=b;}
inline void xEventGroupClearBits(Group* p,EventBits_t b){p->bits&=~b;}
inline EventBits_t xEventGroupWaitBits(Group* p,EventBits_t,int,int,TickType_t){return p->bits;}
using esp_event_base_t=const char*;
#define ESP_EVENT_DEFINE_BASE(x) static const char* x=#x
inline const char *WIFI_EVENT="wifi",*IP_EVENT="ip";
constexpr int ESP_EVENT_ANY_ID=-1,WIFI_EVENT_STA_START=1,WIFI_EVENT_STA_DISCONNECTED=2,WIFI_EVENT_AP_STACONNECTED=3,IP_EVENT_STA_GOT_IP=4,IP_EVENT_STA_LOST_IP=5;
struct wifi_event_sta_disconnected_t {uint8_t reason=0;int8_t rssi=0;};
using Handler=void(*)(void*,esp_event_base_t,int32_t,void*);
struct Registration {Handler fn;void* arg;esp_event_base_t base;int id;bool live=true;};
using esp_event_handler_instance_t=Registration*;
inline std::recursive_mutex event_mutex;
inline std::vector<std::unique_ptr<Registration>> handlers;
inline std::mutex queue_mutex;
inline std::condition_variable queue_cv;
inline std::queue<std::function<void()>> jobs;
inline bool event_done=false;
inline std::thread::id event_thread;
inline std::mutex phase_mutex;
inline std::condition_variable phase_cv;
inline bool block_default=false,default_entered=false,allow_default=false,cleanup_queued=false;
inline std::atomic<bool> default_active=false;
inline std::atomic<int> released_netifs=0;
inline bool fail_register=false;
inline void post_job(std::function<void()> job){std::lock_guard lock(queue_mutex);jobs.push(std::move(job));queue_cv.notify_all();}
inline void on_event_loop(std::function<void()> job){std::promise<void> done;auto ready=done.get_future();post_job([&]{job();done.set_value();});ready.get();}
inline void run_events(){event_thread=std::this_thread::get_id();for(;;){std::function<void()> job;{std::unique_lock lock(queue_mutex);queue_cv.wait(lock,[]{return event_done||!jobs.empty();});if(event_done&&jobs.empty())return;job=std::move(jobs.front());jobs.pop();}std::lock_guard lock(event_mutex);job();}}
inline int esp_event_loop_create_default(){return ESP_OK;}
inline int esp_event_handler_instance_register(esp_event_base_t base,int id,Handler fn,void* arg,Registration** out){if(fail_register)return ESP_ERR_NO_MEM;std::lock_guard lock(event_mutex);auto p=std::make_unique<Registration>(Registration{fn,arg,base,id});*out=p.get();handlers.push_back(std::move(p));return ESP_OK;}
inline int esp_event_handler_instance_unregister(esp_event_base_t,int,Registration* p){std::lock_guard lock(event_mutex);p->live=false;return ESP_OK;}
inline int esp_event_post(esp_event_base_t base,int id,void*,size_t,TickType_t){post_job([=]{for(auto& p:handlers)if(p->live&&p->base==base&&(p->id==id||p->id==ESP_EVENT_ANY_ID))p->fn(p->arg,base,id,nullptr);});{std::lock_guard lock(phase_mutex);cleanup_queued=true;phase_cv.notify_all();}return ESP_OK;}
struct esp_netif_t {bool ap;};struct esp_netif_config_t {bool ap;};
struct esp_netif_ip_info_t {struct {uint32_t addr;} ip;};
inline uint32_t current_sta_ip=0;
inline int esp_netif_get_ip_info(esp_netif_t*,esp_netif_ip_info_t* out){out->ip.addr=current_sta_ip;return ESP_OK;}
#define ESP_NETIF_DEFAULT_WIFI_AP() esp_netif_config_t{true}
#define ESP_NETIF_DEFAULT_WIFI_STA() esp_netif_config_t{false}
inline int esp_netif_init(){return ESP_OK;}
inline bool fail_ap_netif=false;
inline int ap_netif_attempts=0;
inline esp_netif_t* esp_netif_new(const esp_netif_config_t* c){if(c->ap){++ap_netif_attempts;if(fail_ap_netif)return nullptr;}return new esp_netif_t{c->ap};}
inline int esp_netif_attach_wifi_ap(esp_netif_t*){return ESP_OK;}
inline int esp_netif_attach_wifi_station(esp_netif_t*){return ESP_OK;}
inline int esp_wifi_set_default_wifi_ap_handlers(){return ESP_OK;}
inline int esp_wifi_set_default_wifi_sta_handlers(){return ESP_OK;}
inline int esp_netif_set_hostname(esp_netif_t*,const char*){return ESP_OK;}
inline void esp_netif_destroy_default_wifi(esp_netif_t* p){assert(!default_active);assert(std::this_thread::get_id()==event_thread);++released_netifs;delete p;}
struct wifi_init_config_t {};
#define WIFI_INIT_CONFIG_DEFAULT() wifi_init_config_t{}
struct wifi_config_t {struct {uint8_t ssid[32],password[64];}sta;struct {uint8_t ssid[32],password[64],ssid_len,channel,max_connection,authmode;}ap;};
constexpr int WIFI_MODE_STA=0,WIFI_MODE_APSTA=1,WIFI_MODE_AP=2,WIFI_IF_STA=0,WIFI_IF_AP=1,WIFI_AUTH_OPEN=0,WIFI_AUTH_WPA2_PSK=1;
inline int esp_wifi_init(wifi_init_config_t*){return ESP_OK;}
inline int esp_wifi_set_mode(int){return ESP_OK;}
inline bool fail_ap_config=false;
inline int esp_wifi_set_config(int interface_id,wifi_config_t*){return interface_id==WIFI_IF_AP&&fail_ap_config?ESP_FAIL:ESP_OK;}
inline int esp_wifi_start(){return ESP_OK;}
inline int connect_calls=0;
inline bool fail_connect=false,busy_connect=false;
inline int esp_wifi_connect(){++connect_calls;return busy_connect?ESP_ERR_WIFI_STATE:(fail_connect?ESP_FAIL:ESP_OK);}
inline int esp_wifi_stop(){if(block_default){post_job([]{default_active=true;{std::unique_lock lock(phase_mutex);default_entered=true;phase_cv.notify_all();phase_cv.wait(lock,[]{return allow_default;});}default_active=false;});std::unique_lock lock(phase_mutex);phase_cv.wait(lock,[]{return default_entered;});}return ESP_OK;}
inline int esp_wifi_deinit(){return ESP_OK;}
struct ip_event_got_ip_t {struct{struct{uint32_t addr;}ip;}ip_info;};
struct Timer {bool active=false;void(*callback)(void*)=nullptr;void* arg=nullptr;};using esp_timer_handle_t=Timer*;
constexpr int ESP_TIMER_TASK=0;
struct esp_timer_create_args_t {void(*callback)(void*);void* arg;int dispatch_method;const char* name;bool skip_unhandled_events;};
inline bool fail_timer_start=false;
inline int live_timers=0;
inline int esp_timer_create(const esp_timer_create_args_t* args,Timer** p){*p=new Timer{false,args->callback,args->arg};++live_timers;return ESP_OK;}
inline int esp_timer_start_periodic(Timer* p,uint64_t){if(fail_timer_start)return ESP_FAIL;p->active=true;return ESP_OK;}
inline int esp_timer_stop(Timer* p){p->active=false;return ESP_OK;}
inline int esp_timer_stop_blocking(Timer* p,TickType_t){return esp_timer_stop(p);}
inline bool esp_timer_is_active(Timer* p){return p->active;}
inline int esp_timer_delete(Timer* p){delete p;--live_timers;return ESP_OK;}
