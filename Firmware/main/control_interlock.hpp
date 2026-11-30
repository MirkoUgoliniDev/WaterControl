#pragma once

#include "leak_guard.hpp"
#include "valve_3point.hpp"

namespace watercontrol {

// Serializza gli ingressi della protezione con i comandi dell'applicazione.
// Il solo mutex di LeakGuard non protegge il successivo comando alla valvola:
// un allarme potrebbe chiudere fra alarm_latched() e open(). Le callback emesse
// da update/tick possono usare direttamente la valvola, ma non rientrare qui.
class ControlInterlock {
public:
    ControlInterlock(LeakGuard& leak, ValveActuator* valve) : leak_(leak), valve_(valve) {}
    ControlInterlock(const ControlInterlock&) = delete;
    ControlInterlock& operator=(const ControlInterlock&) = delete;
    bool valid() const { return gate_.valid(); }

    void update(const MeterReading& reading) { raii::Lock lock(gate_); leak_.update(reading); }
    void tick(int64_t now) { raii::Lock lock(gate_); leak_.tick(now); }
    void acknowledge() { raii::Lock lock(gate_); leak_.acknowledge(); }
    void set_enabled(bool enabled) { raii::Lock lock(gate_); leak_.set_enabled(enabled); }
    void set_auto_close(bool auto_close) { raii::Lock lock(gate_); leak_.set_auto_close(auto_close); }

    esp_err_t open()
    {
        raii::Lock lock(gate_);
        if (leak_.alarm_latched() || !valve_) return ESP_ERR_INVALID_STATE;
        return valve_->open();
    }
    esp_err_t close()
    {
        raii::Lock lock(gate_);
        return valve_ ? valve_->close() : ESP_ERR_INVALID_STATE;
    }
    // Ciclo di esercizio della valvola: mai con un allarme perdita agganciato
    // (la valvola deve restare dove l'allarme l'ha lasciata). Sotto lo stesso
    // gate di open(): nessun allarme puo' inserirsi fra il controllo e l'avvio,
    // e uno successivo interrompe l'esercizio con la sua chiusura forzata.
    esp_err_t exercise_valve()
    {
        raii::Lock lock(gate_);
        if (leak_.alarm_latched() || !valve_) return ESP_ERR_INVALID_STATE;
        return valve_->exercise();
    }
    esp_err_t reset_valve_fault()
    {
        raii::Lock lock(gate_);
        if (leak_.alarm_latched() || !valve_) return ESP_ERR_INVALID_STATE;
        return valve_->reset_fault();
    }
    bool prepare_reboot()
    {
        raii::Lock lock(gate_);
        if (leak_.alarm_latched()) return false;
        return !valve_ || valve_->prepare_reboot();
    }
    void cancel_reboot()
    {
        raii::Lock lock(gate_);
        if (valve_) valve_->cancel_reboot();
    }
    template<class Restart>
    esp_err_t commit_reboot(Restart&& restart)
    {
        // Mantiene la barriera fino alla chiamata di reset: un semplice check
        // nella guard non impedisce un allarme fra il consenso e esp_restart.
        raii::Lock lock(gate_);
        if (leak_.alarm_latched() || (valve_ && !valve_->prepare_reboot()))
            return ESP_ERR_INVALID_STATE;
        return restart();
    }

private:
    raii::Mutex gate_;
    LeakGuard& leak_;
    ValveActuator* const valve_;
};

} // namespace watercontrol
