#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
using esp_err_t=int;
constexpr int ESP_OK=0,ESP_FAIL=-1,ESP_ERR_INVALID_ARG=1,ESP_ERR_INVALID_STATE=2;
inline const char* esp_err_to_name(int){return "fake";}
#define ESP_LOGE(...) ((void)0)
#define ESP_LOGI(...) ((void)0)
using TickType_t=uint32_t;
using BaseType_t=int;
constexpr int pdTRUE=1;
constexpr TickType_t portMAX_DELAY=UINT32_MAX;
#define pdMS_TO_TICKS(ms) (static_cast<TickType_t>((ms)/10))
struct Semaphore { bool mutex; int count; };
using SemaphoreHandle_t=Semaphore*;
inline bool fail_allocation=false;
inline int allocated_semaphores=0;
inline SemaphoreHandle_t xSemaphoreCreateMutex(){if(fail_allocation)return nullptr;++allocated_semaphores;return new Semaphore{true,1};}
inline SemaphoreHandle_t xSemaphoreCreateBinary(){if(fail_allocation)return nullptr;++allocated_semaphores;return new Semaphore{false,0};}
inline void vSemaphoreDelete(SemaphoreHandle_t s){--allocated_semaphores;delete s;}
inline int xSemaphoreTake(SemaphoreHandle_t s,TickType_t){if(!s||!s->count)return 0;--s->count;return 1;}
inline int xSemaphoreGive(SemaphoreHandle_t s){s->count=1;return 1;}
struct FakeTask {TickType_t parked_at; bool never_park=false;};
using TaskHandle_t=FakeTask*;
enum eTaskState{eRunning,eSuspended};
inline TickType_t ticks=0;
inline FakeTask current{0};
inline int deleted_tasks=0,zero_delays=0;
inline TaskHandle_t xTaskGetCurrentTaskHandle(){return &current;}
inline TickType_t xTaskGetTickCount(){return ticks;}
inline eTaskState eTaskGetState(TaskHandle_t t){return !t->never_park && ticks>=t->parked_at?eSuspended:eRunning;}
inline void vTaskDelete(TaskHandle_t){++deleted_tasks;}
inline void vTaskSuspend(TaskHandle_t){}
inline void vTaskDelay(TickType_t amount){if(!amount)++zero_delays;ticks+=amount;}
using gpio_num_t=int;
constexpr int GPIO_NUM_NC=-1,GPIO_MODE_OUTPUT=1,GPIO_MODE_INPUT=2,
 GPIO_PULLUP_DISABLE=0,GPIO_PULLUP_ENABLE=1,GPIO_PULLDOWN_DISABLE=0,GPIO_PULLDOWN_ENABLE=1,GPIO_INTR_DISABLE=0;
#define GPIO_IS_VALID_GPIO(pin) ((pin)>=0 && (pin)<49)
#define GPIO_IS_VALID_OUTPUT_GPIO(pin) GPIO_IS_VALID_GPIO(pin)
struct gpio_config_t {uint64_t pin_bit_mask;int mode,pull_up_en,pull_down_en,intr_type;};
inline int gpio_set_level(int,uint32_t){return ESP_OK;}
inline int gpio_config(const gpio_config_t*){return ESP_OK;}
inline int gpio_get_level(int){return 1;}
using uart_port_t=int;using uart_parity_t=int;
constexpr int UART_NUM_MAX=3,UART_DATA_8_BITS=8,UART_STOP_BITS_1=1,UART_HW_FLOWCTRL_DISABLE=0,
 UART_SCLK_DEFAULT=0,UART_PIN_NO_CHANGE=-1,UART_MODE_RS485_HALF_DUPLEX=1;
struct uart_config_t {int baud_rate,data_bits,parity,stop_bits,flow_ctrl,source_clk;};
inline int drivers=0,uart_failure_phase=0;
inline int uart_driver_install(int,int,int,int,void*,int){if(uart_failure_phase==1)return ESP_FAIL;++drivers;return ESP_OK;}
inline int uart_driver_delete(int){--drivers;return ESP_OK;}
inline int uart_param_config(int,const uart_config_t*){return uart_failure_phase==2?ESP_FAIL:ESP_OK;}
inline int uart_set_pin(int,int,int,int,int){return uart_failure_phase==3?ESP_FAIL:ESP_OK;}
inline int uart_set_mode(int,int){return uart_failure_phase==4?ESP_FAIL:ESP_OK;}
inline int uart_flush_input(int){return ESP_OK;}
inline int uart_write_bytes(int,const char*,size_t n){return static_cast<int>(n);}
inline int uart_read_bytes(int,void*,uint32_t,TickType_t){return 0;}
inline int uart_wait_tx_done(int,TickType_t){return ESP_OK;}
