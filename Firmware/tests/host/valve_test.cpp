#include "fake.hpp"
#include <cassert>
#define private public
#include "../../components/valve_3point/valve_3point.hpp"
#undef private
#include "../../components/valve_3point/valve_3point.cpp"
#include "../../components/provisioning/multipart_header.hpp"
using namespace watercontrol;
int main(){
 ValveConfig c;c.dir_gpio=5;c.enable_gpio=6;auto valve=ValveActuator::create(c);assert(valve);
 assert(valve->close(true)==ESP_OK);assert(!valve->prepare_reboot());
 // Captured work remains active even while state still reports the old position.
 valve->pending_=false;valve->manoeuvre_active_=true;assert(!valve->prepare_reboot());
 valve->manoeuvre_active_=false;assert(valve->prepare_reboot());
 assert(valve->open()==ESP_ERR_INVALID_STATE);assert(!valve->enable_.active);
 valve->cancel_reboot();assert(valve->close(true)==ESP_OK);
 int waits=0;fake_wait=[&]{if(++waits==2)valve->running_=false;};valve->task_main();fake_wait={};
 assert(valve->state()==ValveState::Closed && !valve->manoeuvre_active_ && !valve->pending_);
 assert(valve->prepare_reboot());
 // Header ending in second network chunk: firmware bytes must not count as header.
 std::string wire=std::string(1500,'h')+"\r\n\r\n"+std::string(2044,'f');
 MultipartHeader h;size_t offset=0;
 for(size_t end:{size_t(1500),wire.size()}) {
  while(offset<end){auto result=h.consume(wire[offset++]);assert(result!=MultipartHeader::Result::TooLong);if(result==MultipartHeader::Result::Complete)break;}
 }
 assert(offset==1504 && h.size()==1504);
 MultipartHeader long_header;for(int i=0;i<3072;i++)assert(long_header.consume('x')==MultipartHeader::Result::More);
 assert(long_header.consume('x')==MultipartHeader::Result::TooLong);
 puts("Valve reboot and multipart regression scenarios passed");
}
