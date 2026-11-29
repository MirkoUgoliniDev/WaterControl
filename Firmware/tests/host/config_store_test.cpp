#include "../../components/config_store/config_store.cpp"
#include <cassert>
#include <limits>
using namespace watercontrol;
int main() {
    auto store=ConfigStore::open();
    WaterControlSettings settings;
    std::memset(settings.wifi_ssid,'x',sizeof(settings.wifi_ssid));
    settings.leak_flow_threshold=std::numeric_limits<float>::quiet_NaN();
    settings.meter_baud=UINT32_MAX;
    assert(settings.save(*store)==ESP_OK);
    assert(numbers["cfg_ok"]==1 && numbers["mtr_baud"]==2400);
    assert(strings["wifi_ssid"].size()==32);
    WaterControlSettings loaded;
    numbers["mtr_addr"]=257; // must not narrow to legal address 1 before validation
    assert(loaded.load(*store)==ESP_OK && loaded.meter_slave_addr==1);
    numbers["mtr_addr"]=258; // old implementation silently picked address 2
    assert(loaded.load(*store)==ESP_OK && loaded.meter_slave_addr==1);
    assert(std::isfinite(loaded.leak_flow_threshold));
    sets=commits=0;fail_set_at=1;
    assert(settings.save(*store)==ESP_FAIL && sets==1 && commits==0);
    fail_set_at=0;sets=commits=0;fail_commit_at=1;
    assert(settings.save(*store)==ESP_FAIL && sets==1 && commits==1);
    fail_commit_at=0;
    // Interrupt each write after invalidation: no partially saved generation
    // may re-enable opening on boot or restore a mixed Wi-Fi configuration.
    sets=commits=0;fail_set_at=0;
    assert(settings.save(*store)==ESP_OK);
    const int successful_set_count=sets;
    for (int phase=2;phase<=successful_set_count;++phase) {
        sets=commits=0;fail_set_at=0;
        assert(settings.save(*store)==ESP_OK);
        sets=commits=0;fail_set_at=phase;
        assert(settings.save(*store)==ESP_FAIL);
        assert(numbers["cfg_ok"]==0);
        WaterControlSettings recovered;
        assert(recovered.load(*store)==ESP_OK && !recovered.complete);
        assert(!recovered.wifi_configured() && !recovered.valve_open_on_boot);
    }
    fail_set_at=0;
    // Leak latch survives resets and a configuration save, until acknowledged.
    assert(persist_leak_latch(*store,2)==ESP_OK && numbers[kLeakLatchKey]==2);
    assert(settings.save(*store)==ESP_OK && numbers[kLeakLatchKey]==2);
    assert(store->get_u32(kLeakLatchKey,0)==2);
    assert(persist_leak_latch(*store,0)==ESP_OK && !numbers.count(kLeakLatchKey));
    assert(persist_leak_latch(*store,0)==ESP_OK);  // already absent is not an error
    // An oversized NVS string must preserve a bounded fallback, including the
    // in-place fallback used by load(), without touching adjacent bytes.
    strings["oversized"]=std::string(256,'x');
    char fallback[8]="safe";
    store->get_str("oversized",fallback,sizeof(fallback),fallback);
    assert(std::strcmp(fallback,"safe")==0);
    char bounded[8]{};
    store->get_str("oversized",bounded,sizeof(bounded),"fallback-too-long");
    assert(std::strcmp(bounded,"fallbac")==0);
    numbers["cfg_ok"]=0;
    numbers["vlv_boot"]=1;
    numbers["lk_on"]=0;
    numbers["lk_close"]=1;
    strings["adm_pass"]="secret-recovery";
    assert(loaded.load(*store)==ESP_OK);
    assert(!loaded.complete && !loaded.wifi_configured());
    assert(!loaded.valve_open_on_boot && loaded.leak_guard_enabled && !loaded.leak_auto_close);
    assert(std::strcmp(loaded.admin_password, "secret-recovery")==0);
    const int before=commits;
    store.reset();
    assert(commits==before && closes==1);
    std::puts("PASS: production configuration validation and NVS failure ordering");
}
