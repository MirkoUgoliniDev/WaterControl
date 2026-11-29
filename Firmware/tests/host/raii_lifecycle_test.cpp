#include "../../components/wc_raii/wc_raii.cpp"
#include <cassert>
#include <cstdio>
using namespace watercontrol::raii;
int main() {
    {
        Mutex mutex;
        { Lock held(mutex); Lock busy(mutex, std::try_to_lock); assert(!busy.owns_lock()); }
        { Lock acquired(mutex, std::try_to_lock); assert(acquired.owns_lock()); }
    }
    assert(allocated_semaphores == 0);
    fail_allocation = true;
    { Mutex mutex; BinarySemaphore exited; assert(!mutex.valid()); assert(!exited.take(0)); }
    fail_allocation = false;
    {
        BinarySemaphore exited;
        FakeTask worker{25}; TaskHandle_t handle=&worker;
        ticks=0; exited.give();
        assert(task_join(handle, exited));
        assert(!handle && ticks==25 && zero_delays==0);
        // Regression: timeout consumes the signal; a retry must still join.
        FakeTask slow_worker{100}; handle=&slow_worker;
        ticks=0; exited.give();
        assert(!task_join(handle, exited, 3) && handle);
        assert(task_join(handle, exited, 100) && !handle);
        assert(deleted_tasks == 2);
        // A timed-out initial wait does not delete a still-live task.
        FakeTask unsignalled_worker{0}; handle=&unsignalled_worker;
        assert(!task_join(handle, exited, 0) && handle && deleted_tasks==2);
        exited.give();
        assert(task_join(handle, exited, 0) && !handle && deleted_tasks==3);
        // Tick arithmetic must remain bounded when the scheduler clock wraps.
        FakeTask wrap_worker{0,true}; handle=&wrap_worker;
        ticks=UINT32_MAX-1; exited.give();
        assert(!task_join(handle, exited, 3) && handle && ticks==1);
        wrap_worker.never_park=false;
        assert(task_join(handle, exited, 0) && !handle);
    }
    {
        UartPort port;
        assert(port.configure(1,17,18,-1,2400,0)==ESP_OK);
        assert(port.configure(2,17,18,-1,2400,0)==ESP_ERR_INVALID_STATE);
        assert(drivers==1);
    }
    assert(drivers==0 && allocated_semaphores==0);
    for (int phase=1;phase<=4;++phase) {
        UartPort port;
        uart_failure_phase=phase;
        assert(port.configure(1,17,18,19,2400,0)==ESP_FAIL);
        assert(!port.installed() && drivers==0);
        // Every failed stage must relinquish ownership and allow a clean retry.
        uart_failure_phase=0;
        assert(port.configure(1,17,18,19,2400,0)==ESP_OK && drivers==1);
    }
    assert(drivers==0);
    {
        GpioOut pin;
        assert(pin.configure(5,false)==ESP_OK);
        assert(pin.configure(6,false)==ESP_ERR_INVALID_STATE);
    }
    std::puts("PASS: production RAII ownership, OOM, join retry and 100 Hz scheduling");
}
