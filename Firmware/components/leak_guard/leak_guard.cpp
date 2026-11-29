#include "leak_guard.hpp"

#include <cmath>

#include "esp_log.h"
#include "esp_timer.h"
#include "meter_panda.hpp"

namespace watercontrol {

namespace {

const char* TAG = "leak_guard";

constexpr int64_t kUsPerSecond = 1000000;

// Limiti di plausibilita'. Non sono vincoli fisici stretti: servono solo a
// tenere i valori lontani dall'overflow e dai confronti degeneri.
constexpr uint32_t kMaxContinuousMinutes = 7u * 24u * 60u;  // una settimana
constexpr uint32_t kMaxMeterSilenceS = 24u * 60u * 60u;     // un giorno
constexpr float kMaxFlowThresholdM3h = 1000.0f;
constexpr float kMaxVolumeLimitM3 = 10000.0f;

}  // namespace

void LeakGuardConfig::sanitize()
{
    const LeakGuardConfig defaults{};

    if (!std::isfinite(flow_threshold_m3h) || flow_threshold_m3h < 0.0f ||
        flow_threshold_m3h > kMaxFlowThresholdM3h) {
        ESP_LOGW(TAG, "flow_threshold_m3h non valida (%.3f), uso %.3f",
                 static_cast<double>(flow_threshold_m3h),
                 static_cast<double>(defaults.flow_threshold_m3h));
        flow_threshold_m3h = defaults.flow_threshold_m3h;
    }

    if (!std::isfinite(volume_limit_m3) || volume_limit_m3 < 0.0f ||
        volume_limit_m3 > kMaxVolumeLimitM3) {
        ESP_LOGW(TAG, "volume_limit_m3 non valido (%.3f), uso %.3f",
                 static_cast<double>(volume_limit_m3),
                 static_cast<double>(defaults.volume_limit_m3));
        volume_limit_m3 = defaults.volume_limit_m3;
    }

    if (continuous_minutes > kMaxContinuousMinutes) {
        ESP_LOGW(TAG, "continuous_minutes fuori range (%lu), limitato a %lu",
                 static_cast<unsigned long>(continuous_minutes),
                 static_cast<unsigned long>(kMaxContinuousMinutes));
        continuous_minutes = kMaxContinuousMinutes;
    }

    if (meter_silence_s > kMaxMeterSilenceS) {
        ESP_LOGW(TAG, "meter_silence_s fuori range (%lu), limitato a %lu",
                 static_cast<unsigned long>(meter_silence_s),
                 static_cast<unsigned long>(kMaxMeterSilenceS));
        meter_silence_s = kMaxMeterSilenceS;
    }
}

const char* to_string(LeakState state)
{
    switch (state) {
        case LeakState::Disabled: return "disabled";
        case LeakState::Idle:     return "idle";
        case LeakState::Flowing:  return "flowing";
        case LeakState::Alarm:    return "alarm";
    }
    return "invalid";
}

const char* to_string(LeakReason reason)
{
    switch (reason) {
        case LeakReason::None:           return "none";
        case LeakReason::ContinuousFlow: return "continuous_flow";
        case LeakReason::VolumeLimit:    return "volume_limit";
        case LeakReason::MeterSilent:    return "meter_silent";
    }
    return "invalid";
}

LeakGuard::LeakGuard(const LeakGuardConfig& config) : cfg_(config)
{
    cfg_.sanitize();
    state_ = cfg_.enabled ? LeakState::Idle : LeakState::Disabled;
    ESP_LOGI(TAG, "sorveglianza %s: soglia %.3f m3/h, continuo %lu min, volume %.3f m3, autoclose %s",
             cfg_.enabled ? "attiva" : "disattivata",
             static_cast<double>(cfg_.flow_threshold_m3h),
             static_cast<unsigned long>(cfg_.continuous_minutes),
             static_cast<double>(cfg_.volume_limit_m3), cfg_.auto_close ? "si" : "no");
}

void LeakGuard::update(const MeterReading& reading)
{
    if (!reading.valid) {
        return;
    }

    // Un frame Modbus con CRC corretto puo' comunque contenere un float non
    // finito: un contatore a ultrasuoni emette NaN quando perde il segnale sui
    // trasduttori (tubo vuoto, aria in linea, cristallo scollegato). Ogni
    // confronto con NaN e' falso, quindi il guard concludeva "non sta scorrendo",
    // tornava in Idle e restava li' mentre l'acqua usciva -- e siccome il frame
    // era formalmente valido, nemmeno MeterSilent scattava. Una lettura non
    // finita e' una non-lettura: non aggiorna last_reading_us_, cosi' il criterio
    // di silenzio la conta come assenza di dati e prima o poi allarma.
    if (!std::isfinite(reading.flow_m3h) || !std::isfinite(reading.total_m3)) {
        ESP_LOGW(TAG, "lettura non finita ignorata (portata %.3f, totale %.3f)",
                 static_cast<double>(reading.flow_m3h), static_cast<double>(reading.total_m3));
        return;
    }

    LeakEvent event{};
    bool fire = false;
    LeakCallback cb = nullptr;
    void* ctx = nullptr;

    {
        raii::Lock lock(mutex_);

        // Una lettura vecchia/negativa non deve riavvolgere la sorveglianza o
        // convertire una durata negativa in miliardi di secondi unsigned.
        if (reading.timestamp_us < 0 ||
            (seen_reading_ && reading.timestamp_us < last_reading_us_)) return;
        // Un intervallo senza dati non dimostra un flusso continuo. Ripartire
        // anche se il worker del contatore precede tick() al recupero.
        if ((reason_ == LeakReason::None || reason_ == LeakReason::MeterSilent) &&
            seen_reading_ && cfg_.meter_silence_s > 0 &&
            reading.timestamp_us - last_reading_us_ >=
                static_cast<int64_t>(cfg_.meter_silence_s) * kUsPerSecond) {
            end_episode();
        }
        last_reading_us_ = reading.timestamp_us;
        seen_reading_ = true;

        if (!cfg_.enabled) {
            // Allineato a set_enabled()/set_config(): senza ripulire l'episodio,
            // snapshot() riportava Disabled con volume e durata residui.
            end_episode();
            state_ = LeakState::Disabled;
            return;
        }

        // Il diagnostico resta latched, ma non disarma la protezione al ritorno
        // dei dati: puo' essere sostituito da un allarme di perdita piu' grave.
        if (reason_ != LeakReason::None && reason_ != LeakReason::MeterSilent) {
            return;
        }

        const bool flowing = reading.flow_m3h > 0.0f &&
                             reading.flow_m3h >= cfg_.flow_threshold_m3h;

        if (!flowing) {
            if (episode_active_) {
                ESP_LOGI(TAG, "erogazione conclusa: %.4f m3 in %lu s",
                         static_cast<double>(episode_volume_),
                         static_cast<unsigned long>(episode_seconds_));
            }
            end_episode();
            state_ = reason_ == LeakReason::MeterSilent ? LeakState::Alarm : LeakState::Idle;
            return;
        }

        if (!episode_active_) {
            episode_active_ = true;
            episode_start_us_ = reading.timestamp_us;
            episode_start_total_ = reading.total_m3;
            episode_volume_ = 0.0f;
            episode_seconds_ = 0;
            ESP_LOGD(TAG, "inizio erogazione a %.4f m3", static_cast<double>(reading.total_m3));
        }

        state_ = reason_ == LeakReason::MeterSilent ? LeakState::Alarm : LeakState::Flowing;
        episode_seconds_ = static_cast<uint32_t>((reading.timestamp_us - episode_start_us_) /
                                                 kUsPerSecond);
        episode_volume_ = reading.total_m3 - episode_start_total_;
        if (episode_volume_ < 0.0f) {
            // Il totalizzatore e' andato all'indietro: contatore riavviato o
            // sostituito. Si riparte dall'attuale invece di dare un allarme
            // basato su un volume assurdo.
            ESP_LOGW(TAG, "totalizzatore regredito, episodio riallineato");
            episode_start_total_ = reading.total_m3;
            episode_volume_ = 0.0f;
        }

        LeakReason hit = LeakReason::None;
        if (cfg_.volume_limit_m3 > 0.0f && episode_volume_ >= cfg_.volume_limit_m3) {
            hit = LeakReason::VolumeLimit;
        } else if (cfg_.continuous_minutes > 0 &&
                   // Il prodotto va calcolato a 64 bit: continuous_minutes e' un
                   // uint32_t che arriva dal portale e su 32 bit wrappava.
                   // sanitize() lo limita gia', questo e' il secondo sbarramento.
                   static_cast<uint64_t>(episode_seconds_) >=
                       static_cast<uint64_t>(cfg_.continuous_minutes) * 60u) {
            hit = LeakReason::ContinuousFlow;
        }

        if (hit != LeakReason::None) {
            raise(hit, reading.flow_m3h);
            event.reason = hit;
            event.episode_volume_m3 = episode_volume_;
            event.episode_seconds = episode_seconds_;
            event.flow_m3h = reading.flow_m3h;
            event.auto_close_requested = cfg_.auto_close;
            event.seq = alarm_seq_;
            cb = callback_;
            ctx = callback_ctx_;
            fire = true;
        }
    }

    if (fire) {
        log_alarm(event);
        if (cb != nullptr) {
            cb(event, ctx);
        }
    }
}

void LeakGuard::tick(int64_t now_us)
{
    LeakEvent event{};
    bool fire = false;
    LeakCallback cb = nullptr;
    void* ctx = nullptr;

    {
        raii::Lock lock(mutex_);

        if (now_us < 0) return;
        if (!seen_tick_) {
            first_tick_us_ = now_us;
            seen_tick_ = true;
        }

        if (!cfg_.enabled ||
            (reason_ != LeakReason::None && reason_ != LeakReason::MeterSilent) ||
            cfg_.meter_silence_s == 0) {
            return;
        }

        // Finche' il contatore non ha mai risposto il silenzio si misura dal
        // primo tick, cioe' dall'avvio. Prima questo ramo usciva subito: con il
        // cavo RS485 staccato, la polarita' A/B invertita o l'indirizzo Modbus
        // sbagliato, il dispositivo non sorvegliava nulla e non lo diceva a
        // nessuno -- l'unica condizione in cui non puo' accorgersi di una perdita
        // era anche l'unica che non generava alcun evento.
        const int64_t reference_us = seen_reading_ ? last_reading_us_ : first_tick_us_;
        const int64_t silence_us = now_us - reference_us;
        if (silence_us < static_cast<int64_t>(cfg_.meter_silence_s) * kUsPerSecond) {
            return;
        }

        // Anche un secondo gap interrompe l'episodio, senza duplicare il
        // diagnostico gia' latched e senza contare il tempo non osservato.
        if (reason_ == LeakReason::MeterSilent) {
            end_episode();
            return;
        }

        if (!seen_reading_) {
            ESP_LOGE(TAG, "il contatore non ha mai risposto dall'avvio");
        }

        raise(LeakReason::MeterSilent, 0.0f);
        // La finestra di silenzio riparte da adesso. Senza questo, dopo un
        // acknowledge il tick successivo (250 ms dopo) ricalcolava lo stesso
        // silenzio, ancora scaduto, e rialzava l'allarme: l'ack era di fatto
        // impossibile finche' il contatore non tornava a rispondere, e ogni
        // tentativo generava una nuova chiusura della valvola.
        last_reading_us_ = now_us;
        first_tick_us_ = now_us;
        event.reason = LeakReason::MeterSilent;
        event.episode_volume_m3 = episode_volume_;
        event.episode_seconds = static_cast<uint32_t>(silence_us / kUsPerSecond);
        end_episode();
        event.auto_close_requested = false;  // senza dati non si chiude d'ufficio
        event.seq = alarm_seq_;
        cb = callback_;
        ctx = callback_ctx_;
        fire = true;
    }

    if (fire) {
        log_alarm(event);
        if (cb != nullptr) {
            cb(event, ctx);
        }
    }
}

void LeakGuard::raise(LeakReason reason, float flow)
{
    (void)flow;
    state_ = LeakState::Alarm;
    reason_ = reason;
    ++alarm_seq_;
}

// Tenuta fuori dal mutex di proposito: ESP_LOGE prende il lock di esp_log e
// scrive sulla console UART, che con la vfs bloccante costa ~9 ms per riga a
// 115200 bps, piu' la formattazione di tre double. Farlo sotto lock significava
// bloccare per quel tempo chiunque chiedesse snapshot() -- cioe' il ciclo di
// sicurezza del main -- proprio nell'istante dell'allarme.
void LeakGuard::log_alarm(const LeakEvent& event) const
{
    ESP_LOGE(TAG, "ALLARME %s: %.4f m3 in %lu s, portata %.3f m3/h%s",
             to_string(event.reason), static_cast<double>(event.episode_volume_m3),
             static_cast<unsigned long>(event.episode_seconds),
             static_cast<double>(event.flow_m3h),
             event.auto_close_requested ? " -> richiesta chiusura" : "");
}

bool LeakGuard::alarm_pending(uint32_t seq) const
{
    raii::Lock lock(mutex_);
    return state_ == LeakState::Alarm && alarm_seq_ == seq;
}

bool LeakGuard::alarm_latched() const
{
    raii::Lock lock(mutex_);
    return state_ == LeakState::Alarm || reason_ != LeakReason::None;
}

void LeakGuard::restore_alarm(LeakReason reason)
{
    if (reason != LeakReason::ContinuousFlow && reason != LeakReason::VolumeLimit) return;
    raii::Lock lock(mutex_);
    end_episode();
    // Come set_enabled(false): con la sorveglianza spenta resta la traccia in
    // reason_, e alarm_latched() continua a bloccare OPEN fino all'acknowledge.
    state_ = cfg_.enabled ? LeakState::Alarm : LeakState::Disabled;
    reason_ = reason;
    ++alarm_seq_;
}

void LeakGuard::end_episode()
{
    episode_active_ = false;
    episode_volume_ = 0.0f;
    episode_seconds_ = 0;
    episode_start_us_ = 0;
    episode_start_total_ = 0.0f;
}

void LeakGuard::acknowledge()
{
    raii::Lock lock(mutex_);
    // Anche con la sorveglianza disattivata: set_enabled(false) porta lo stato a
    // Disabled ma lascia reason_ come traccia dell'allarme non riconosciuto.
    if (state_ != LeakState::Alarm && reason_ == LeakReason::None) {
        return;
    }
    ESP_LOGW(TAG, "allarme %s riconosciuto", to_string(reason_));
    if (reason_ == LeakReason::MeterSilent) {
        // Il periodo di grazia parte dall'ack, anche se l'allarme e' rimasto
        // aperto per ore; ripartire da raise() causava un riallarme immediato.
        last_reading_us_ = esp_timer_get_time();
        first_tick_us_ = last_reading_us_;
        seen_tick_ = true;
    }
    reason_ = LeakReason::None;
    end_episode();
    state_ = cfg_.enabled ? LeakState::Idle : LeakState::Disabled;
}

void LeakGuard::set_enabled(bool enabled)
{
    raii::Lock lock(mutex_);
    cfg_.enabled = enabled;
    if (!enabled) {
        end_episode();
        // reason_ NON viene azzerato se c'era un allarme: disattivare la
        // sorveglianza non e' un acknowledge. Prima lo era di fatto, e la
        // sequenza "leak/enable OFF" + "valve/set OPEN" riapriva l'acqua con una
        // perdita in corso, saltando il rifiuto che protegge quel comando.
        state_ = LeakState::Disabled;
    } else if (state_ == LeakState::Disabled) {
        state_ = reason_ == LeakReason::None ? LeakState::Idle : LeakState::Alarm;
    }
    ESP_LOGI(TAG, "sorveglianza %s", enabled ? "attivata" : "disattivata");
}

void LeakGuard::set_auto_close(bool auto_close)
{
    raii::Lock lock(mutex_);
    cfg_.auto_close = auto_close;
    ESP_LOGI(TAG, "chiusura automatica %s", auto_close ? "attivata" : "disattivata");
}

void LeakGuard::set_config(const LeakGuardConfig& config)
{
    LeakGuardConfig checked = config;
    checked.sanitize();

    raii::Lock lock(mutex_);
    const bool was_enabled = cfg_.enabled;
    cfg_ = checked;
    if (!cfg_.enabled) {
        end_episode();
        state_ = LeakState::Disabled;
    } else if (!was_enabled) {
        state_ = reason_ == LeakReason::None ? LeakState::Idle : LeakState::Alarm;
    }
}

LeakGuardConfig LeakGuard::config() const
{
    raii::Lock lock(mutex_);
    return cfg_;
}

LeakState LeakGuard::state() const
{
    raii::Lock lock(mutex_);
    return state_;
}

LeakReason LeakGuard::reason() const
{
    raii::Lock lock(mutex_);
    return reason_;
}

float LeakGuard::episode_volume_m3() const
{
    raii::Lock lock(mutex_);
    return episode_volume_;
}

LeakSnapshot LeakGuard::snapshot() const
{
    raii::Lock lock(mutex_);
    LeakSnapshot out;
    out.state = state_;
    out.reason = reason_;
    out.episode_volume_m3 = episode_volume_;
    out.episode_seconds = episode_seconds_;
    out.enabled = cfg_.enabled;
    out.auto_close = cfg_.auto_close;
    return out;
}

uint32_t LeakGuard::episode_seconds() const
{
    raii::Lock lock(mutex_);
    return episode_seconds_;
}

void LeakGuard::set_callback(LeakCallback cb, void* ctx)
{
    raii::Lock lock(mutex_);
    callback_ = cb;
    callback_ctx_ = ctx;
}

}  // namespace watercontrol
