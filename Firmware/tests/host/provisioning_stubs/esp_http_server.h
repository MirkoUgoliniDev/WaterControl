#pragma once
#include "esp_err.h"
#include <algorithm>
#include <vector>
struct httpd_req_t { void* user_ctx=nullptr; size_t content_len=0; std::map<std::string,std::string> headers, response_headers; std::string body, response, status="200 OK"; size_t consumed=0; };
using httpd_handle_t=void*;
struct httpd_config_t { bool lru_purge_enable=false; int stack_size=0,server_port=80; unsigned max_open_sockets=7; };
#define HTTPD_DEFAULT_CONFIG() httpd_config_t{}
constexpr int HTTP_GET=0,HTTP_POST=1,HTTPD_RESP_USE_STRLEN=-1,HTTPD_500_INTERNAL_SERVER_ERROR=500,HTTPD_400_BAD_REQUEST=400;
struct httpd_uri_t { const char* uri; int method; esp_err_t (*handler)(httpd_req_t*); void* user_ctx; };
inline std::vector<httpd_uri_t> routes;
inline httpd_config_t last_httpd_config;
inline int httpd_start(void** s,const httpd_config_t* c){*s=(void*)1;routes.clear();last_httpd_config=*c;return 0;}
inline int httpd_stop(void*){return 0;}
inline int httpd_register_uri_handler(void*,const httpd_uri_t* u){routes.push_back(*u);return 0;}
inline size_t httpd_req_get_hdr_value_len(httpd_req_t*r,const char*k){auto i=r->headers.find(k);return i==r->headers.end()?0:i->second.size();}
inline int httpd_req_get_hdr_value_str(httpd_req_t*r,const char*k,char*out,size_t n){auto i=r->headers.find(k);if(i==r->headers.end()||i->second.size()>=n)return ESP_FAIL;std::memcpy(out,i->second.c_str(),i->second.size()+1);return 0;}
inline int httpd_resp_set_status(httpd_req_t*r,const char*s){r->status=s;return 0;}
inline int httpd_resp_set_hdr(httpd_req_t*r,const char*k,const char*v){r->response_headers[k]=v;return 0;}
inline int httpd_resp_set_type(httpd_req_t*r,const char*t){return httpd_resp_set_hdr(r,"Content-Type",t);}
inline int httpd_resp_send(httpd_req_t*r,const char*b,int n){r->response.assign(b,n<0?std::strlen(b):n);return 0;}
inline int httpd_resp_send_err(httpd_req_t*r,int e,const char*b){r->status=std::to_string(e);return httpd_resp_send(r,b,-1);}
inline int httpd_req_recv(httpd_req_t*r,char*out,size_t n){n=std::min(n,r->body.size()-r->consumed);std::memcpy(out,r->body.data()+r->consumed,n);r->consumed+=n;return (int)n;}
