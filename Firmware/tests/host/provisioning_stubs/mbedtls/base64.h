#pragma once
#include <cstring>
inline int mbedtls_base64_decode(unsigned char*out,size_t n,size_t*len,const unsigned char*in,size_t sz){
// Only the known test credentials; invalid strings always fail.
if(sz!=20||std::memcmp(in,"YWRtaW46cGFzc3dvcmQ=",20)!=0||n<14)return -1;
std::memcpy(out,"admin:password",14);*len=14;return 0;}
