#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <string>
#include <vector>
#include <functional>
#include <mutex>
#include <memory>
#include <atomic>
#include <array>
#include <cstdio>
#include <stdexcept>
using esp_err_t=int;
constexpr int ESP_OK=0, ESP_FAIL=-1, ESP_ERR_INVALID_ARG=1, ESP_ERR_INVALID_STATE=2,
 ESP_ERR_NO_MEM=3, ESP_ERR_NOT_FOUND=4, ESP_ERR_INVALID_SIZE=5, ESP_ERR_INVALID_RESPONSE=6,
 ESP_ERR_HTTPS_OTA_IN_PROGRESS=7;
inline const char* esp_err_to_name(int){return "fake";}
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
using TickType_t=uint32_t; using TaskHandle_t=void*; using UBaseType_t=unsigned;
constexpr int pdPASS=1,pdTRUE=1; constexpr uint32_t portMAX_DELAY=0xffffffff;
#define configTICK_RATE_HZ 1000
#define configMAX_PRIORITIES 25
#define portNUM_PROCESSORS 2
#define pdMS_TO_TICKS(x) (static_cast<TickType_t>(x))
inline TickType_t fake_ticks=0;
inline std::function<void()> fake_wait;
inline std::function<void()> fake_delay;
inline std::function<void(void(*)(void*),void*)> fake_task_create_hook;
inline int xTaskCreate(void(*f)(void*),const char*,unsigned,void* arg,unsigned,void** t){*t=(void*)1;if(fake_task_create_hook)fake_task_create_hook(f,arg);return pdPASS;}
inline void xTaskNotifyGive(void*){}
inline void ulTaskNotifyTake(int,uint32_t){if(fake_wait)fake_wait();}
inline void vTaskDelete(void*){}
inline void vTaskDelay(uint32_t t){fake_ticks+=t;if(fake_delay)fake_delay();}
inline TickType_t xTaskGetTickCount(){return fake_ticks;}
using StackType_t=uint32_t;
inline unsigned uxTaskGetStackHighWaterMark(void*){return 512;}
namespace watercontrol::raii {
class Mutex { mutable std::mutex m; public: bool valid()const{return true;} void lock()const{m.lock();} void unlock()const{m.unlock();} };
class Lock { const Mutex& m; public: Lock(const Mutex& v):m(v){m.lock();} ~Lock(){m.unlock();} };
inline std::function<void()> fake_semaphore_take_hook;
inline bool fake_semaphore_take_result=true;
class BinarySemaphore { public: bool valid()const{return true;} bool take(uint32_t)const{if(fake_semaphore_take_hook)fake_semaphore_take_hook();return fake_semaphore_take_result;} void give()const{} };
inline bool task_join(TaskHandle_t& task, const BinarySemaphore&, TickType_t = portMAX_DELAY){task=nullptr;return true;}
inline void task_exit_park(){} // i task host vengono eseguiti sincronicamente dal test
}
struct esp_partition_t {const char* label; size_t size;};
inline esp_partition_t fake_running{"ota_0",0x1e0000},fake_next{"ota_1",0x1e0000};
enum esp_ota_img_states_t {ESP_OTA_IMG_VALID,ESP_OTA_IMG_PENDING_VERIFY,ESP_OTA_IMG_INVALID};
inline esp_ota_img_states_t fake_image=ESP_OTA_IMG_VALID;
inline int fake_writes=0,fake_restarts=0,fake_downloads=0,fake_http_requests=0;
inline bool fake_download_fail=false;
inline int fake_http_cleanups=0, fake_https_aborts=0, fake_https_finishes=0;
inline int fake_https_perform_result=ESP_OK;
inline std::function<void()> fake_https_perform_hook;
using esp_ota_handle_t=unsigned; constexpr int OTA_WITH_SEQUENTIAL_WRITES=0;
inline const esp_partition_t* esp_ota_get_running_partition(){return &fake_running;}
inline const esp_partition_t* esp_ota_get_next_update_partition(void*){return &fake_next;}
inline int esp_ota_get_state_partition(const esp_partition_t*,esp_ota_img_states_t* s){*s=fake_image;return ESP_OK;}
inline int esp_ota_begin(const esp_partition_t*,int,esp_ota_handle_t* h){*h=1;return ESP_OK;}
inline int esp_ota_write(unsigned,const void*,size_t){++fake_writes;return ESP_OK;}
inline int esp_ota_end(unsigned){return ESP_OK;}
inline void esp_ota_abort(unsigned){}
// Come IDF: riscrivere il boot sulla partizione in esecuzione la rimette in NEW,
// cioe' pending verify al riavvio. fake_boot_sets conta le scritture di otadata.
inline const esp_partition_t* fake_boot=&fake_running; inline int fake_boot_sets=0;
inline int esp_ota_set_boot_partition(const esp_partition_t* p){++fake_boot_sets;fake_boot=p;return ESP_OK;}
inline const esp_partition_t* esp_ota_get_boot_partition(){return fake_boot;}
inline int esp_ota_mark_app_valid_cancel_rollback(){fake_image=ESP_OTA_IMG_VALID;return ESP_OK;}
struct Restart {};
inline void esp_restart(){++fake_restarts;throw Restart{};}
inline int esp_ota_mark_app_invalid_rollback_and_reboot(){fake_image=ESP_OTA_IMG_INVALID;esp_restart();return ESP_OK;}
struct esp_app_desc_t { const char* version; };
inline const esp_app_desc_t* esp_app_get_description(){static esp_app_desc_t d{"1.0.0"};return &d;}
inline int esp_crt_bundle_attach(void*){return 0;}
struct esp_http_client_config_t {const char* url=nullptr; int timeout_ms=0; bool keep_alive_enable=false; int(*crt_bundle_attach)(void*)=nullptr;};
using esp_http_client_handle_t=void*;
inline std::string fake_body=R"({"version":"1.1.0","url":"http://host/fw.bin"})";
inline int fake_status=200;
inline size_t fake_http_offset=0;
inline int fake_http_read_limit=512;
inline bool fake_http_chunked=false;
inline std::function<void()> fake_http_hook;
inline void* esp_http_client_init(esp_http_client_config_t*){return (void*)1;}
inline int esp_http_client_open(void*,int){++fake_http_requests;fake_http_offset=0;if(fake_http_hook)fake_http_hook();return ESP_OK;}
inline int64_t esp_http_client_fetch_headers(void*){return fake_http_chunked?0:fake_body.size();}
inline int esp_http_client_get_status_code(void*){return fake_status;}
inline int esp_http_client_read(void*,char* b,int n){int len=(int)(fake_body.size()-fake_http_offset);if(len>n)len=n;if(len>fake_http_read_limit)len=fake_http_read_limit;memcpy(b,fake_body.data()+fake_http_offset,len);fake_http_offset+=len;return len;}
inline bool esp_http_client_is_complete_data_received(void*){return true;}
inline void esp_http_client_close(void*){}
inline void esp_http_client_cleanup(void*){++fake_http_cleanups;}
struct esp_https_ota_config_t {esp_http_client_config_t* http_config;};
using esp_https_ota_handle_t=void*;
inline int esp_https_ota_begin(esp_https_ota_config_t*,void** h){++fake_downloads;*h=fake_download_fail?nullptr:(void*)1;return fake_download_fail?ESP_FAIL:ESP_OK;}
inline int esp_https_ota_get_image_size(void*){return 4;}
inline int esp_https_ota_get_image_len_read(void*){return 4;}
inline int esp_https_ota_perform(void*){if(fake_https_perform_hook)fake_https_perform_hook();return fake_https_perform_result;}
inline bool esp_https_ota_is_complete_data_received(void*){return true;}
inline int esp_https_ota_finish(void*){++fake_https_finishes;return ESP_OK;}
inline void esp_https_ota_abort(void*){++fake_https_aborts;}
using esp_event_base_t=const char*;
using esp_mqtt_client_handle_t=void*;
enum esp_mqtt_event_id_t {MQTT_EVENT_ANY,MQTT_EVENT_CONNECTED,MQTT_EVENT_DISCONNECTED,MQTT_EVENT_DATA,MQTT_EVENT_ERROR,MQTT_EVENT_BEFORE_CONNECT,MQTT_USER_EVENT};
using esp_transport_handle_t=void*;
enum esp_mqtt_client_connection_state_t {MQTT_CLIENT_STATE_DISCONNECTED,MQTT_CLIENT_STATE_CONNECTED,MQTT_CLIENT_STATE_INIT};
inline esp_mqtt_client_connection_state_t fake_mqtt_state=MQTT_CLIENT_STATE_DISCONNECTED;
inline std::function<void()> fake_transport_close_hook, fake_mqtt_stop_hook;
inline int fake_mqtt_start_result=ESP_OK, fake_mqtt_register_result=ESP_OK;
inline int fake_mqtt_custom_failures=0, fake_mqtt_custom_calls=0, fake_mqtt_stops=0, fake_mqtt_destroys=0;
inline void(*fake_mqtt_event_handler)(void*,const char*,int32_t,void*)=nullptr;
inline void* fake_mqtt_event_ctx=nullptr;
inline std::function<void()> fake_mqtt_custom_hook;
inline int esp_transport_close(void*){if(fake_transport_close_hook)fake_transport_close_hook();return 0;}
inline esp_transport_handle_t esp_mqtt_client_get_transport(void*,char*){return (void*)2;}
inline esp_mqtt_client_connection_state_t esp_mqtt_client_get_state(void*){return fake_mqtt_state;}
enum esp_mqtt_error_type_t {MQTT_ERROR_TYPE_NONE,MQTT_ERROR_TYPE_TCP_TRANSPORT,MQTT_ERROR_TYPE_CONNECTION_REFUSED,MQTT_ERROR_TYPE_SUBSCRIBE_FAILED};
struct esp_mqtt_error_codes_t {esp_mqtt_error_type_t error_type=MQTT_ERROR_TYPE_NONE;int connect_return_code=0;int esp_transport_sock_errno=0;};
struct esp_mqtt_event_t {char* topic=nullptr;int topic_len=0;char* data=nullptr;int data_len=0;int total_data_len=0;int current_data_offset=0;bool retain=false;esp_mqtt_error_codes_t* error_handle=nullptr;};
struct esp_mqtt_client_config_t {
 struct {struct {const char* uri=nullptr;} address;} broker;
 struct {const char *client_id=nullptr,*username=nullptr;struct {const char* password=nullptr;} authentication;} credentials;
 struct {struct {const char *topic=nullptr,*msg=nullptr;int msg_len=0,qos=0,retain=0;} last_will;int keepalive=0;} session;
 struct {int stack_size=0;} task; struct {int limit=0;} outbox;
};
struct Published {std::string topic,payload;};
inline std::vector<Published> published;
inline bool fake_enqueue_fail=false;
inline std::function<void()> fake_subscribe_hook;
inline void* esp_mqtt_client_init(esp_mqtt_client_config_t*){return (void*)1;}
inline int esp_mqtt_client_register_event(void*,int,void(*handler)(void*,const char*,int32_t,void*),void* ctx){fake_mqtt_event_handler=handler;fake_mqtt_event_ctx=ctx;return fake_mqtt_register_result;}
inline int esp_mqtt_client_start(void*){return fake_mqtt_start_result;}
inline void esp_mqtt_client_stop(void*){++fake_mqtt_stops;if(fake_mqtt_stop_hook)fake_mqtt_stop_hook();}
inline void esp_mqtt_client_destroy(void*){++fake_mqtt_destroys;}
inline int esp_mqtt_dispatch_custom_event(void*,esp_mqtt_event_t* event){++fake_mqtt_custom_calls;if(fake_mqtt_custom_failures>0){--fake_mqtt_custom_failures;return ESP_FAIL;}if(fake_mqtt_custom_hook)fake_mqtt_custom_hook();else fake_mqtt_event_handler(fake_mqtt_event_ctx,nullptr,MQTT_USER_EVENT,event);return ESP_OK;}
inline int esp_mqtt_client_subscribe(void*,const char*,int){if(fake_subscribe_hook)fake_subscribe_hook();return 1;}
inline int esp_mqtt_client_enqueue(void*,const char* t,const char* p,int,int,bool,bool){if(fake_enqueue_fail)return -2;published.push_back({t,p});return 1;}

using gpio_num_t=int; using BaseType_t=int;
constexpr int GPIO_NUM_NC=-1,tskNO_AFFINITY=-1,ESP_ERR_TIMEOUT=8;
#define GPIO_IS_VALID_OUTPUT_GPIO(x) ((x)>=0 && (x)<49)
#define GPIO_IS_VALID_GPIO(x) GPIO_IS_VALID_OUTPUT_GPIO(x)
#define ESP_LOGD(...) ((void)0)
#define portTICK_PERIOD_MS 1
inline int xTaskCreatePinnedToCore(void(*f)(void*),const char* n,unsigned s,void* p,unsigned pr,void** t,int){return xTaskCreate(f,n,s,p,pr,t);}
namespace watercontrol::raii {
class GpioOut;
inline std::function<void(const GpioOut*, bool)> fake_gpio_write_hook;
class GpioOut {public: bool active=false;int configure(int,bool){return ESP_OK;}void set(bool v){if(fake_gpio_write_hook)fake_gpio_write_hook(this,v);active=v;}};
inline std::array<int,49> fake_gpio_levels = []{std::array<int,49> v{};v.fill(1);return v;}();
inline std::array<bool,49> fake_gpio_inputs{};
class GpioIn {
 int pin_=-1;bool active_high_=false;
 public:
 int configure(int pin,bool high){if(!GPIO_IS_VALID_GPIO(pin))return ESP_ERR_INVALID_ARG;pin_=pin;active_high_=high;fake_gpio_inputs[pin]=true;return ESP_OK;}
 bool present()const{return pin_>=0;}
 bool active()const{return present() && fake_gpio_levels[pin_]==(active_high_?1:0);}
};
}

// esp_timer: il tempo host avanza con i tick simulati da vTaskDelay (1 tick = 1 ms).
inline int64_t esp_timer_get_time(){return static_cast<int64_t>(fake_ticks)*1000;}
