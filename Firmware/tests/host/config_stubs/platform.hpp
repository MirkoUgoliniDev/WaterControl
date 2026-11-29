#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <map>
#include <string>
using esp_err_t=int;using nvs_handle_t=unsigned;
constexpr int ESP_OK=0,ESP_FAIL=-1,ESP_ERR_INVALID_STATE=1,NVS_READWRITE=0,
 ESP_ERR_NVS_NO_FREE_PAGES=2,ESP_ERR_NVS_NEW_VERSION_FOUND=3,ESP_ERR_NVS_NOT_FOUND=4,ESP_MAC_WIFI_STA=0;
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
inline const char* esp_err_to_name(int){return "fake";}
inline std::map<std::string,uint32_t> numbers;
inline std::map<std::string,std::string> strings;
inline int sets=0,commits=0,closes=0,fail_set_at=0,fail_commit_at=0;
inline bool set_fails(){return ++sets==fail_set_at;}
inline int nvs_flash_init(){return ESP_OK;}
inline int nvs_flash_erase(){return ESP_OK;}
inline int nvs_open(const char*,int,unsigned* handle){*handle=1;return ESP_OK;}
inline void nvs_close(unsigned){++closes;}
inline int nvs_commit(unsigned){return ++commits==fail_commit_at?ESP_FAIL:ESP_OK;}
inline int nvs_get_u32(unsigned,const char* k,uint32_t* v){auto i=numbers.find(k);if(i==numbers.end())return ESP_FAIL;*v=i->second;return ESP_OK;}
inline int nvs_get_i32(unsigned h,const char*k,int32_t*v){uint32_t tmp=0;auto e=nvs_get_u32(h,k,&tmp);*v=static_cast<int32_t>(tmp);return e;}
inline int nvs_get_u8(unsigned h,const char*k,uint8_t*v){uint32_t tmp=0;auto e=nvs_get_u32(h,k,&tmp);*v=static_cast<uint8_t>(tmp);return e;}
inline int nvs_get_str(unsigned,const char*k,char*v,size_t*len){auto i=strings.find(k);if(i==strings.end()||*len<=i->second.size())return ESP_FAIL;std::memcpy(v,i->second.c_str(),i->second.size()+1);return ESP_OK;}
inline int nvs_set_u32(unsigned,const char*k,uint32_t v){if(set_fails())return ESP_FAIL;numbers[k]=v;return ESP_OK;}
inline int nvs_set_i32(unsigned h,const char*k,int32_t v){return nvs_set_u32(h,k,v);}
inline int nvs_set_u8(unsigned h,const char*k,uint8_t v){return nvs_set_u32(h,k,v);}
inline int nvs_set_str(unsigned,const char*k,const char*v){if(set_fails())return ESP_FAIL;strings[k]=v;return ESP_OK;}
inline int nvs_erase_key(unsigned,const char*k){const auto n=numbers.erase(k)+strings.erase(k);return n?ESP_OK:ESP_ERR_NVS_NOT_FOUND;}
inline int nvs_erase_all(unsigned){numbers.clear();strings.clear();return ESP_OK;}
inline uint8_t fake_mac[6]={0xab,0xab,0xab,0xab,0xab,0xab};
inline esp_err_t fake_mac_result=ESP_OK;
inline int esp_read_mac(uint8_t* out,int){if(fake_mac_result!=ESP_OK)return fake_mac_result;std::memcpy(out,fake_mac,6);return ESP_OK;}
