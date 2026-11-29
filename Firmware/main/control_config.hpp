#pragma once

#include "meter_panda.hpp"

namespace watercontrol {

// ESP-IDF uart_read_bytes riusa il timeout per ogni chunk, anche di un
// solo byte. Con eco: 8 byte richiesta + 3 header + 2*N registri + 2 CRC,
// piu' i byte spuri scartati prima dell'header. Si aggiungono i mutex dei
// read (header diviso in due, eco, dati, scarti) e un'attesa TX. Non
// assumere che ciascun read abbia una singola deadline globale (SDK uart.c).
inline constexpr uint64_t kMeterTimeoutWindows = 8 + 3 + 2 * PandaMeter::kRegisterCount + 2 +
                                                PandaMeter::kMaxLeadingJunk +
                                                (5 + PandaMeter::kMaxLeadingJunk) + 1;

// poll_ms e' la pausa DOPO una transazione, non la distanza fra due letture.
// Conserva almeno la grazia storica di 300 s e lascia terminare un intero
// ciclo con tutti i retry prima di dichiarare il contatore silenzioso.
inline uint32_t meter_silence_seconds(MeterConfig meter)
{
    meter.sanitize();
    const uint64_t attempts = static_cast<uint64_t>(meter.retries) + 1;
    const uint64_t transaction_ms = attempts * kMeterTimeoutWindows * meter.response_timeout_ms +
                                    static_cast<uint64_t>(meter.retries) * 100;
    // Cinque secondi aggiuntivi per tick, callback e normale scheduling;
    // non e' una garanzia contro uno stallo illimitato del sistema.
    const uint64_t seconds =
        (static_cast<uint64_t>(meter.poll_ms) + transaction_ms + 999) / 1000 + 5;
    // I limiti di MeterConfig portano al massimo a 5976 s, ben sotto il limite
    // di 86400 s di LeakGuardConfig; nessun clamp che tronchi il ciclo valido.
    return static_cast<uint32_t>(seconds < 300 ? 300 : seconds);
}

}  // namespace watercontrol
