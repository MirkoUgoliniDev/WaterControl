#include "../../components/provisioning/provisioning.cpp"
#include <cassert>
#include <cstdio>
using namespace watercontrol;
httpd_req_t invoke(const char* route, const std::string& body="", const std::string& token="",
                   const std::string& origin="", bool auth=true, const std::string& content_type="") {
    httpd_req_t req; req.body=body;req.content_len=body.size();
    if(auth)req.headers["Authorization"]="Basic YWRtaW46cGFzc3dvcmQ=";
    req.headers["Host"]="watercontrol.local";
    if(!token.empty())req.headers["X-CSRF-Token"]=token;
    if(!origin.empty())req.headers["Origin"]=origin;
    if(!content_type.empty())req.headers["Content-Type"]=content_type;
    for(const auto& r:routes)if(std::strcmp(route,r.uri)==0){req.user_ctx=r.user_ctx;r.handler(&req);return req;}
    assert(false);return req;
}
int main(){
    auto store=ConfigStore::open();WaterControlSettings settings;std::strcpy(settings.admin_password,"password");
    OtaUpdater ota;auto server=ProvisioningServer::create(*store,settings,&ota);assert(server);
    // httpd (sessions + 3 internal sockets) must leave lwIP sockets for MQTT and OTA.
    assert(last_httpd_config.max_open_sockets<=4);
    assert(invoke("/csrf","","","",false).status=="401 Unauthorized");
    auto reply=invoke("/csrf");const auto token=reply.response;
    assert(token.size()==64&&reply.response_headers["Cache-Control"]=="no-store");
    auto page=invoke("/");assert(page.status=="200 OK"&&page.response.find(token)!=std::string::npos);
    assert(page.response_headers["Cache-Control"]=="no-store");
    const std::string device_id=settings.device_id;
    assert(page.response.find("<legend>Dispositivo</legend>")!=std::string::npos);
    assert(page.response.find("name=dname")!=std::string::npos);
    assert(page.response.find("maxlength=47 required")!=std::string::npos);
    assert(page.response.find("value='"+device_id+"' readonly")!=std::string::npos);
    assert(page.response.find("name=devid")==std::string::npos);
    std::memset(settings.wifi_ssid, '\'', sizeof(settings.wifi_ssid)-1);
    std::memset(settings.mqtt_uri, '\'', sizeof(settings.mqtt_uri)-1);
    std::memset(settings.mqtt_user, '\'', sizeof(settings.mqtt_user)-1);
    std::memset(settings.device_name, '"', sizeof(settings.device_name)-1);
    auto worst_page=invoke("/");assert(worst_page.status=="200 OK");
    std::strcpy(settings.device_name,"WaterControl");
    std::strcpy(settings.mqtt_uri,"mqtt://broker");
    assert(page.response_headers.count("Access-Control-Allow-Origin")==0);
    for(const char* route:{"/save","/update","/confirm"}){
        for(auto bad:{std::string{},std::string(64,'0'),token+"x"}){
            auto r=invoke(route,"lclose=1",bad);assert(r.status=="403 Forbidden"&&r.consumed==0);
        }
        for(const char* origin:{"http://evil.local","null","http://watercontrol.local.evil","https://watercontrol.local"}){
            auto r=invoke(route,"lclose=1",token,origin);assert(r.status=="403 Forbidden"&&r.consumed==0);
        }
    }
    assert(sets==0&&commits==0&&ota.begins==0&&ota.reboots==0&&ota.confirms==0);
    // Manual confirmation: hidden and a no-op without a pending image, shown and
    // effective with one. Independent from MQTT by design.
    assert(page.response.find("action=/confirm")==std::string::npos);
    assert(invoke("/confirm","",token).status=="200 OK"&&ota.confirms==0);
    ota.pending=true;
    assert(invoke("/").response.find("action=/confirm")!=std::string::npos);
    assert(invoke("/confirm","",token,"http://watercontrol.local").status=="200 OK"&&ota.confirms==1&&!ota.pending);
    assert(invoke("/").response.find("action=/confirm")==std::string::npos);
    for (const std::string body : {"devid="+device_id, std::string("devid="), std::string("devid=other"),
                                  std::string("de%76id=other"), std::string("dname="), std::string("dname=+++"),
                                  std::string("dname=%C0%AF"), std::string("dname=%ED%A0%80"),
                                  std::string("dname=%E2%82"), std::string("dname=%C2%80"),
                                  std::string("dname=%00"), "dname="+std::string(48,'a'),
                                  std::string("dname=Valid&dname=")}) {
        auto r=invoke("/save","lclose=1&"+body,token);
        assert(r.status=="400"&&sets==0&&commits==0&&ota.reboots==0);
        assert(std::string(settings.device_id)==device_id);
        assert(std::string(settings.device_name)=="WaterControl"&&!settings.leak_auto_close);
    }
    for(const char* uri:{"mqtts://broker:8883","ws://broker","mqtt://","mqtt://broker:0","mqtt://broker:65536","mqtt://user:pass@broker","mqtt://broker/path"}){
        auto r=invoke("/save",std::string("lclose=1&muri=")+uri,token);
        assert(r.status=="400"&&!settings.leak_auto_close&&sets==0&&commits==0&&ota.reboots==0);
    }
    auto oversized=invoke("/save","lclose=1&muri=mqtt://"+std::string(100,'a'),token);
    assert(oversized.status=="400"&&sets==0&&commits==0);
    auto saved=invoke("/save","lclose=1&muri=mqtt://broker:1883&dname=Acqua+citt%C3%A0+%27%3C%26%22%5C",token,"http://watercontrol.local:80");
    assert(saved.status=="200 OK"&&settings.leak_auto_close&&commits>0&&ota.reboots==1);
    const std::string saved_name="Acqua città '<&\"\\";
    assert(std::string(settings.device_name)==saved_name&&std::string(settings.device_id)==device_id);
    WaterControlSettings reloaded; reloaded.load(*store);
    assert(std::string(reloaded.device_name)==saved_name);
    page=invoke("/");
    assert(page.response.find("Acqua città &#39;&lt;&amp;&quot;\\")!=std::string::npos);
    auto status=invoke("/status");
    assert(status.status=="200 OK"&&status.response.find("\"device_name\":\"Acqua città '<&\\\"\\\\\"")!=std::string::npos);
    assert(status.response.find("\"device_id\":\""+device_id+"\"")!=std::string::npos);
    auto raw=invoke("/update","firmware",token);assert(raw.status=="200 OK"&&ota.begins==1&&ota.bytes==8&&ota.finishes==1);
    std::string multipart="--abc\r\nContent-Disposition: form-data; name=\"firmware\"; filename=\"a.bin\"\r\nContent-Type: application/octet-stream\r\n\r\nfirmware\r\n--abc--\r\n";
    auto upload=invoke("/update",multipart,token,"http://watercontrol.local",true,"multipart/form-data; boundary=abc");
    assert(upload.status=="200 OK"&&ota.begins==2&&ota.bytes==8&&ota.finishes==2);
    server.reset();server=ProvisioningServer::create(*store,settings,&ota);
    assert(invoke("/csrf").response!=token);
    assert(invoke("/save","lclose=0",token).status=="403 Forbidden");
    std::puts("PASS: production provisioning handlers reject CSRF/invalid URI before NVS or OTA; valid browser/CLI requests succeed");
}
