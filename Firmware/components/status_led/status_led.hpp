#pragma once

// LED di stato RGB (WS2812 onboard della scheda di sviluppo). Comunica lo stato
// del dispositivo con lampeggi E colori distinguibili a occhio, utile in cabina
// dove non c'e' un monitor seriale collegato.
//
// Il criterio e' che il RITMO porta il significato e il COLORE lo rinforza:
// ogni stato e' riconoscibile dal solo lampeggio, cosi' la segnalazione regge
// anche a bassa luminosita' (dove le tinte miste si confondono) e per chi non
// distingue rosso e verde. Il colore dice a quale famiglia appartiene lo stato:
//
//   BIANCO  avvio
//   BLU     aspetta: non serve fare nulla
//   VERDE   tutto a posto
//   ROSSO   serve un intervento
//
//   Stato         Colore  Ritmo                  Significato
//   ------------  ------  ---------------------  ----------------------------
//   Boot          bianco  fisso                  avvio
//   Provisioning  blu     veloce                 AP attivo: collegarsi e configurare
//   Connecting    blu     doppio lampeggio       ricerca Wi-Fi
//   Offline       blu     battito breve          in rete ma senza broker MQTT
//   Updating      blu     lento regolare         OTA in corso: non togliere corrente
//   Ok            verde   battito breve          tutto a posto, valvola ferma
//   ValveMoving   verde   rapido                 manovra in corso
//   MeterLost     rosso   battito lungo          contatore muto: protezione cieca
//   Alarm         rosso   tre impulsi            perdita: serve acknowledge
//   Fault         rosso   quasi fisso            guasto del dispositivo
//
// Dentro ogni famiglia i ritmi sono tutti distinti, quindi il colore non e' mai
// l'unica informazione. Ok e Offline condividono il battito ma non il colore:
// sono vicini di significato, entrambi "sto funzionando".
//
// Il pattern e' generato da un task dedicato che il distruttore chiude,
// spegnendo il LED. La temporizzazione del WS2812 e' generata dalla periferica
// RMT (componente espressif/led_strip): il task decide solo acceso/spento e
// colore, quindi un ritardo di scheduling non puo' corrompere il segnale.

#include <atomic>
#include <cstdint>
#include <memory>

#include "driver/gpio.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "wc_raii.hpp"

// Dichiarato qui per non trascinare led_strip.h in un header pubblico: il tipo
// serve solo come puntatore opaco, la definizione la vede il solo .cpp.
struct led_strip_t;

namespace watercontrol {

enum class LedPattern : uint8_t {
    Off,
    Boot,
    Provisioning,
    Connecting,
    Offline,      // Wi-Fi presente ma broker MQTT irraggiungibile
    Updating,     // aggiornamento firmware in corso
    Ok,
    ValveMoving,
    MeterLost,    // il contatore non risponde: la protezione perdite e' cieca
    Alarm,
    Fault,
};

const char* to_string(LedPattern pattern);

// Colore a piena scala. La luminosita' effettiva la applica StatusLed.
struct LedColor {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
};

// Proprietario RAII del canale RMT e del LED. Nasce vuoto, configure() alloca,
// il distruttore spegne il LED e libera il canale: nessun percorso di uscita,
// nemmeno una create() fallita a meta', puo' lasciare il RMT allocato o il LED
// acceso.
class LedStripDevice {
public:
    LedStripDevice() = default;
    ~LedStripDevice();

    LedStripDevice(const LedStripDevice&) = delete;
    LedStripDevice& operator=(const LedStripDevice&) = delete;

    esp_err_t configure(gpio_num_t gpio);
    bool valid() const { return handle_ != nullptr; }

    // Colore gia' scalato dal chiamante: qui non si applica alcuna luminosita'.
    esp_err_t show(const LedColor& color);
    void off();

private:
    ::led_strip_t* handle_ = nullptr;
};

struct StatusLedConfig {
    gpio_num_t gpio = GPIO_NUM_NC;
    // Luminosita' per famiglia. Il WS2812 onboard a piena scala e' fastidioso da
    // guardare e non aggiunge leggibilita': gli stati normali restano discreti,
    // mentre la famiglia rossa -- che chiede un intervento -- deve saltare
    // all'occhio anche di sfuggita, attraversando lo sportello di una cabina.
    uint8_t brightness = 25;
    uint8_t brightness_alert = 80;
    uint32_t task_stack = 2560;
    UBaseType_t task_priority = 2;
};

class StatusLed {
public:
    static std::unique_ptr<StatusLed> create(const StatusLedConfig& config);
    ~StatusLed();

    StatusLed(const StatusLed&) = delete;
    StatusLed& operator=(const StatusLed&) = delete;

    void set(LedPattern pattern);
    LedPattern pattern() const;

private:
    StatusLed() = default;
    esp_err_t init(const StatusLedConfig& config);

    static void task_trampoline(void* arg);
    void task_main();

    // Accende con il colore del pattern scalato da cfg_.brightness, o spegne.
    void render(LedPattern pattern, bool on);

    StatusLedConfig cfg_{};
    LedStripDevice strip_{};
    raii::Mutex mutex_{};
    raii::BinarySemaphore task_exited_{};

    TaskHandle_t task_ = nullptr;
    // Fermato dal distruttore, letto dal task: std::atomic invece di volatile,
    // che non definisce alcun ordinamento fra i due.
    std::atomic<bool> running_{false};
    LedPattern pattern_ = LedPattern::Boot;
};

}  // namespace watercontrol
