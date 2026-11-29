#include "fake.hpp"
#include <cassert>
#include <fstream>
#define private public
#include "../../components/ha_mqtt/ha_mqtt.hpp"
#undef private
#include "../../components/ha_mqtt/ha_mqtt.cpp"
using namespace watercontrol;
int main(){
 assert(HaMqtt::valid_device_id("water_01-A"));assert(!HaMqtt::valid_device_id("bad/id"));
 assert(!HaMqtt::valid_device_id(std::string(32,'a').c_str()));
 HaMqttConfig c;strcpy(c.device_name,"Acqua \"casa\"\\test");auto mqtt=HaMqtt::create(c);
 mqtt->on_connected();assert(mqtt->take_snapshot_request());
 std::ofstream output("mqtt-capture.jsonl");
 bool legacy_removed=false;
 for(auto& m:published)if(m.topic.find("/config")!=std::string::npos){
  if(m.payload.empty()){assert(m.topic=="homeassistant/switch/watercontrol/valve/config");legacy_removed=true;continue;}
  output<<m.payload<<"\n";
 }
 assert(legacy_removed);
 // meter/availability=offline must not be published a priori on (re)connect.
 for(auto& m:published)assert(!(m.topic.ends_with("meter/availability")&&m.payload=="offline"));
 int commands=0;mqtt->set_command_callback([](HaCommand,const HaCommandArgs&,void* p){++*static_cast<int*>(p);},&commands);
 std::string t="watercontrol/watercontrol/valve/set",v="OPEN";
 esp_mqtt_event_t e;e.topic=t.data();e.topic_len=(int)t.size();e.data=v.data();e.data_len=e.total_data_len=(int)v.size();
 e.retain=true;mqtt->on_data(e);assert(commands==0);
 e.retain=false;mqtt->on_data(e);assert(commands==1);
 e.total_data_len=8;mqtt->on_data(e);assert(commands==1);e.total_data_len=e.data_len;
 t="wrong/watercontrol/valve/set";e.topic=t.data();e.topic_len=(int)t.size();mqtt->on_data(e);assert(commands==1);
 t="watercontrol/watercontrol/leak/enable";v="garbage";e.topic=t.data();e.topic_len=(int)t.size();e.data=v.data();e.data_len=e.total_data_len=(int)v.size();mqtt->on_data(e);assert(commands==1);
 // Auto-close switch: ON/OFF map to the two commands, anything else is ignored.
 {HaCommand last{};mqtt->set_command_callback([](HaCommand c,const HaCommandArgs&,void* p){*static_cast<HaCommand*>(p)=c;},&last);
  t="watercontrol/watercontrol/leak/auto_close/set";e.topic=t.data();e.topic_len=(int)t.size();
  v="ON";e.data=v.data();e.data_len=e.total_data_len=(int)v.size();mqtt->on_data(e);assert(last==HaCommand::LeakAutoCloseOn);
  v="OFF";e.data=v.data();e.data_len=e.total_data_len=(int)v.size();mqtt->on_data(e);assert(last==HaCommand::LeakAutoCloseOff);
  v="garbage";e.data=v.data();e.data_len=e.total_data_len=(int)v.size();mqtt->on_data(e);assert(last==HaCommand::LeakAutoCloseOff);
  mqtt->set_command_callback([](HaCommand,const HaCommandArgs&,void* p){++*static_cast<int*>(p);},&commands);}
 published.clear();assert(mqtt->publish_leak_auto_close(true));
 assert(published.size()==1&&published[0].topic.ends_with("leak/auto_close")&&published[0].payload=="ON");
 published.clear();assert(mqtt->publish_leak("disabled","none"));bool off=false;for(auto& m:published)if(m.topic.ends_with("leak/alarm"))off=m.payload=="OFF";assert(off);
 // Disabling monitoring preserves an unacknowledged alarm in HA as well.
 published.clear();assert(mqtt->publish_leak("disabled","continuous_flow"));bool latched=false;
 for(auto& m:published)if(m.topic.ends_with("leak/alarm"))latched=m.payload=="ON";assert(latched);
 published.clear();assert(mqtt->publish_leak("disabled","none"));
 for(auto& m:published)if(m.topic.ends_with("leak/alarm"))assert(m.payload=="OFF");
 published.clear();assert(mqtt->publish_valve_feedback("both_active",true));
 assert(published.size()==2 && published[0].topic.ends_with("valve/feedback") && published[0].payload=="both_active");
 assert(published[1].topic.ends_with("valve/feedback_fault") && published[1].payload=="ON");
 assert(mqtt->publish_valve_feedback("not_open_side",false));assert(published.back().payload=="OFF");
 assert(mqtt->publish_ota("1.0.0","1.1.0","failed",42));for(auto& m:published)if(m.topic.ends_with("ota/state")) {assert(m.payload.find("\"in_progress\":false")!=std::string::npos);assert(m.payload.find("\"update_percentage\":null")!=std::string::npos);output<<m.payload<<"\n";}
 MeterValues values;values.pressure_mpa=.5f;assert(mqtt->publish_meter(values));bool bar=false;for(auto& m:published)if(m.topic.ends_with("meter/pressure"))bar=m.payload=="5.000";assert(bar);
 // Il publisher ritenta quando publish restituisce false; il driver conta il rifiuto.
 const auto dropped_before=mqtt->dropped_;
 fake_enqueue_fail=true;assert(!mqtt->publish_leak_enabled(true));assert(mqtt->dropped_==dropped_before+1);fake_enqueue_fail=false;
 // Malformed metadata and oversized commands are rejected before scanning data.
 e.topic_len=-1;e.data_len=e.total_data_len=1000000;mqtt->on_data(e);assert(commands==1);
 t="watercontrol/watercontrol/ota/set";v="http://host/fw.bin\r\n";
 e.topic=t.data();e.topic_len=(int)t.size();e.data=v.data();e.data_len=e.total_data_len=(int)v.size();
 mqtt->on_data(e);assert(commands==1);
 // No offline retry can block on network APIs or consume reconnect snapshot.
 HaMqtt::event_handler(mqtt.get(),nullptr,MQTT_EVENT_DISCONNECTED,nullptr);
 int subscriptions=0;fake_subscribe_hook=[&]{++subscriptions;};
 assert(!mqtt->take_snapshot_request() && subscriptions==0);
 // A retry from an old connection cannot impose backoff on the new one.
 mqtt->on_connected();bool reconnect=true;
 fake_subscribe_hook=[&]{if(reconnect){reconnect=false;HaMqtt::event_handler(mqtt.get(),nullptr,MQTT_EVENT_DISCONNECTED,nullptr);mqtt->on_connected();}};
 fake_enqueue_fail=true;assert(mqtt->take_snapshot_request());
 assert(mqtt->discovery_pending_ && mqtt->discovery_retry_at_us_==0 && mqtt->needs_snapshot());
 fake_enqueue_fail=false;fake_subscribe_hook={};assert(mqtt->take_snapshot_request());
 assert(!mqtt->discovery_pending_);
 // Home Assistant birth repeats discovery and the full snapshot; a retained
 // "online" replayed on every subscribe must not double the connect discovery.
 assert(!mqtt->discovery_pending_);
 t="homeassistant/status";v="online";e.topic=t.data();e.topic_len=(int)t.size();e.data=v.data();e.data_len=e.total_data_len=(int)v.size();
 e.retain=true;mqtt->on_data(e);assert(!mqtt->discovery_pending_);
 e.retain=false;mqtt->on_data(e);assert(mqtt->discovery_pending_&&mqtt->needs_snapshot());
 // Recovery is an explicit, non-retained button command, never an OPEN alias.
 int resets=0;
 mqtt->set_command_callback([](HaCommand command,const HaCommandArgs&,void* p){
     assert(command==HaCommand::ValveResetFault);++*static_cast<int*>(p);
 },&resets);
 t="watercontrol/watercontrol/valve/reset_fault";v="PRESS";
 e.topic=t.data();e.topic_len=(int)t.size();e.data=v.data();e.data_len=e.total_data_len=(int)v.size();
 e.retain=true;mqtt->on_data(e);assert(resets==0);
 e.retain=false;mqtt->on_data(e);assert(resets==1);
 v="OPEN";e.data=v.data();e.data_len=e.total_data_len=(int)v.size();mqtt->on_data(e);assert(resets==1);
 puts("MQTT regression scenarios passed");
}
