#pragma once
#include "esp_err.h"
#include <mutex>
namespace watercontrol {
namespace raii {
struct Mutex {bool valid()const{return true;}};
struct Lock {Lock(Mutex&){} Lock(Mutex&,std::try_to_lock_t){} bool owns_lock()const{return true;}};
}
struct OtaUpdater {int begins=0,writes=0,finishes=0,reboots=0,confirms=0;size_t bytes=0;bool pending=false;
static const char* running_version(){return "test";}
bool pending_verify()const{return pending;}
int confirm_running_image(){++confirms;pending=false;return 0;}
int request_reboot(){++reboots;return 0;}
int push_begin(size_t n){++begins;bytes=n;return 0;}
int push_write(const char*,size_t){++writes;return 0;}
void push_abort(){} int push_finish(){++finishes;return 0;}
};
}
