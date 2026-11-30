#include "config_store.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

#include "esp_log.h"
#include "esp_mac.h"
#include "nvs_flash.h"

namespace watercontrol {

namespace {

const char* TAG = "config_store";

// NVS non ha un tipo float nativo: si serializza il pattern di bit in un u32.
uint32_t float_to_bits(float value)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

float bits_to_float(uint32_t bits)
{
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

}  // namespace

esp_err_t ConfigStore::init_flash()
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "partizione NVS da riformattare (%s)", esp_err_to_name(err));
        err = nvs_flash_erase();
        if (err != ESP_OK) {
            return err;
        }
        err = nvs_flash_init();
    }
    return err;
}

std::unique_ptr<ConfigStore> ConfigStore::open(const char* nvs_namespace)
{
    if (nvs_namespace == nullptr || nvs_namespace[0] == '\0') {
        ESP_LOGE(TAG, "namespace NVS vuoto");
        return nullptr;
    }

    std::unique_ptr<ConfigStore> store(new (std::nothrow) ConfigStore());
    if (!store || store->init(nvs_namespace) != ESP_OK) {
        return nullptr;
    }
    return store;
}

esp_err_t ConfigStore::init(const char* nvs_namespace)
{
    const esp_err_t err = nvs_open(nvs_namespace, NVS_READWRITE, &handle_);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open(%s) fallita: %s", nvs_namespace, esp_err_to_name(err));
        handle_ = 0;
        return err;
    }
    opened_ = true;
    ESP_LOGI(TAG, "namespace '%s' aperto", nvs_namespace);
    return ESP_OK;
}

ConfigStore::~ConfigStore()
{
    if (opened_) {
        // Persistenza esplicita: il teardown non deve confermare scritture fallite.
        nvs_close(handle_);
        opened_ = false;
    }
}

void ConfigStore::get_str(const char* key, char* out, size_t out_len, const char* fallback) const
{
    if (out == nullptr || out_len == 0) {
        return;
    }

    size_t len = out_len;
    if (!opened_ || nvs_get_str(handle_, key, out, &len) != ESP_OK) {
        if (fallback != out) std::snprintf(out, out_len, "%s", fallback != nullptr ? fallback : "");
    }
}

uint32_t ConfigStore::get_u32(const char* key, uint32_t fallback) const
{
    uint32_t value = 0;
    if (opened_ && nvs_get_u32(handle_, key, &value) == ESP_OK) {
        return value;
    }
    return fallback;
}

int32_t ConfigStore::get_i32(const char* key, int32_t fallback) const
{
    int32_t value = 0;
    if (opened_ && nvs_get_i32(handle_, key, &value) == ESP_OK) {
        return value;
    }
    return fallback;
}

bool ConfigStore::get_bool(const char* key, bool fallback) const
{
    uint8_t value = 0;
    if (opened_ && nvs_get_u8(handle_, key, &value) == ESP_OK) {
        return value != 0;
    }
    return fallback;
}

float ConfigStore::get_float(const char* key, float fallback) const
{
    uint32_t bits = 0;
    if (opened_ && nvs_get_u32(handle_, key, &bits) == ESP_OK) {
        return bits_to_float(bits);
    }
    return fallback;
}

esp_err_t ConfigStore::set_str(const char* key, const char* value)
{
    if (!opened_) {
        return ESP_ERR_INVALID_STATE;
    }
    return nvs_set_str(handle_, key, value != nullptr ? value : "");
}

esp_err_t ConfigStore::set_u32(const char* key, uint32_t value)
{
    return opened_ ? nvs_set_u32(handle_, key, value) : ESP_ERR_INVALID_STATE;
}

esp_err_t ConfigStore::set_i32(const char* key, int32_t value)
{
    return opened_ ? nvs_set_i32(handle_, key, value) : ESP_ERR_INVALID_STATE;
}

esp_err_t ConfigStore::set_bool(const char* key, bool value)
{
    return opened_ ? nvs_set_u8(handle_, key, value ? 1 : 0) : ESP_ERR_INVALID_STATE;
}

esp_err_t ConfigStore::set_float(const char* key, float value)
{
    return opened_ ? nvs_set_u32(handle_, key, float_to_bits(value)) : ESP_ERR_INVALID_STATE;
}

esp_err_t ConfigStore::erase(const char* key)
{
    return opened_ ? nvs_erase_key(handle_, key) : ESP_ERR_INVALID_STATE;
}

esp_err_t ConfigStore::erase_all()
{
    if (!opened_) {
        return ESP_ERR_INVALID_STATE;
    }
    ESP_LOGW(TAG, "cancellazione completa del namespace");
    const esp_err_t err = nvs_erase_all(handle_);
    if (err != ESP_OK) {
        return err;
    }
    return nvs_commit(handle_);
}

esp_err_t ConfigStore::commit()
{
    return opened_ ? nvs_commit(handle_) : ESP_ERR_INVALID_STATE;
}

// --- WaterControlSettings ---------------------------------------------------
//
// Le chiavi NVS hanno un limite di 15 caratteri, quindi sono abbreviate.

// Chiave scritta per ULTIMA da save() e azzerata per PRIMA: se il dispositivo
// si riavvia nel mezzo delle scritture, al boot successivo risulta assente e
// load() sa che quello che trova e' un salvataggio a meta'.
namespace {
constexpr const char* kValidKey = "cfg_ok";
}

esp_err_t WaterControlSettings::initialize_identity()
{
    device_id[0] = '\0';
    uint8_t mac[6]{};
    const esp_err_t err = esp_read_mac(mac, ESP_MAC_WIFI_STA);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "identita' MAC non disponibile: %s", esp_err_to_name(err));
        return err;
    }
    std::snprintf(device_id, sizeof(device_id), "watercontrol_%02x%02x%02x%02x%02x%02x",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return ESP_OK;
}

bool WaterControlSettings::valid_device_name(const char* name)
{
    if (name == nullptr) return false;
    size_t length = 0;
    while (length < sizeof(device_name) && name[length] != '\0') ++length;
    if (length == 0 || length == sizeof(device_name)) return false;

    bool visible = false;
    const auto* bytes = reinterpret_cast<const uint8_t*>(name);
    for (size_t i = 0; i < length;) {
        const uint8_t first = bytes[i++];
        uint32_t codepoint = first;
        unsigned continuation = 0;
        uint32_t minimum = 0;
        if (first >= 0xc2 && first <= 0xdf) {
            codepoint = first & 0x1f; continuation = 1; minimum = 0x80;
        } else if (first >= 0xe0 && first <= 0xef) {
            codepoint = first & 0x0f; continuation = 2; minimum = 0x800;
        } else if (first >= 0xf0 && first <= 0xf4) {
            codepoint = first & 0x07; continuation = 3; minimum = 0x10000;
        } else if (first >= 0x80) {
            return false;
        }
        if (i + continuation > length) return false;
        while (continuation-- != 0) {
            const uint8_t next = bytes[i++];
            if ((next & 0xc0) != 0x80) return false;
            codepoint = (codepoint << 6) | (next & 0x3f);
        }
        if (codepoint < minimum || codepoint > 0x10ffff ||
            (codepoint >= 0xd800 && codepoint <= 0xdfff)) return false;
        // C0/C1 controls, line separators and invisible direction/format
        // controls do not belong in a single-line user-visible device name.
        if (codepoint < 0x20 || (codepoint >= 0x7f && codepoint <= 0x9f) ||
            (codepoint >= 0x200b && codepoint <= 0x200f) ||
            (codepoint >= 0x2028 && codepoint <= 0x202e) ||
            (codepoint >= 0x2060 && codepoint <= 0x206f) || codepoint == 0xfeff) return false;
        const bool space = codepoint == 0x20 || codepoint == 0xa0 || codepoint == 0x1680 ||
            (codepoint >= 0x2000 && codepoint <= 0x200a) || codepoint == 0x202f ||
            codepoint == 0x205f || codepoint == 0x3000;
        visible = visible || !space;
    }
    return visible;
}

void WaterControlSettings::sanitize()
{
    const WaterControlSettings defaults;
    // Public aggregate callers can provide unterminated arrays. Bound every
    // string before any C API examines it.
    wifi_ssid[32] = '\0';
    wifi_password[sizeof(wifi_password) - 1] = '\0';
    mqtt_uri[sizeof(mqtt_uri) - 1] = '\0';
    mqtt_user[sizeof(mqtt_user) - 1] = '\0';
    mqtt_password[sizeof(mqtt_password) - 1] = '\0';
    device_id[sizeof(device_id) - 1] = '\0';
    if (!valid_device_name(device_name)) {
        std::memcpy(device_name, defaults.device_name, sizeof(device_name));
    }
    admin_password[sizeof(admin_password) - 1] = '\0';
    ota_manifest_url[sizeof(ota_manifest_url) - 1] = '\0';

    if (meter_slave_addr == 0 || meter_slave_addr > 247) {
        ESP_LOGW(TAG, "mtr_addr %u fuori range, uso %u", static_cast<unsigned>(meter_slave_addr),
                 static_cast<unsigned>(defaults.meter_slave_addr));
        meter_slave_addr = defaults.meter_slave_addr;
    }
    if (meter_baud < 300 || meter_baud > 921600) {
        ESP_LOGW(TAG, "mtr_baud %lu fuori range, uso %lu",
                 static_cast<unsigned long>(meter_baud),
                 static_cast<unsigned long>(defaults.meter_baud));
        meter_baud = defaults.meter_baud;
    }
    if (meter_poll_ms < 1000 || meter_poll_ms > 3600000) {
        ESP_LOGW(TAG, "mtr_poll %lu fuori range, uso %lu",
                 static_cast<unsigned long>(meter_poll_ms),
                 static_cast<unsigned long>(defaults.meter_poll_ms));
        meter_poll_ms = defaults.meter_poll_ms;
    }

    // I tre campi della protezione perdite sono quelli che un valore assurdo
    // trasforma in un pericolo invece che in un malfunzionamento: una soglia NaN
    // spegne la sorveglianza in silenzio, una negativa la tiene in allarme
    // perpetuo, e un numero di minuti enorme faceva wrappare il prodotto per 60
    // riducendo la soglia di flusso continuo a pochi secondi.
    if (!std::isfinite(leak_flow_threshold) || leak_flow_threshold < 0.0f ||
        leak_flow_threshold > 1000.0f) {
        ESP_LOGW(TAG, "lk_flow non valida (%.3f), uso %.3f",
                 static_cast<double>(leak_flow_threshold),
                 static_cast<double>(defaults.leak_flow_threshold));
        leak_flow_threshold = defaults.leak_flow_threshold;
    }
    if (!std::isfinite(leak_volume_limit) || leak_volume_limit < 0.0f ||
        leak_volume_limit > 10000.0f) {
        ESP_LOGW(TAG, "lk_vol non valido (%.3f), uso %.3f",
                 static_cast<double>(leak_volume_limit),
                 static_cast<double>(defaults.leak_volume_limit));
        leak_volume_limit = defaults.leak_volume_limit;
    }
    if (valve_exercise_days > 90) {
        ESP_LOGW(TAG, "vlv_exd fuori range (%lu), limitato a 90",
                 static_cast<unsigned long>(valve_exercise_days));
        valve_exercise_days = 90;
    }
    if (leak_continuous_min > 7u * 24u * 60u) {
        ESP_LOGW(TAG, "lk_mins fuori range (%lu), limitato a %u",
                 static_cast<unsigned long>(leak_continuous_min), 7u * 24u * 60u);
        leak_continuous_min = 7u * 24u * 60u;
    }
}

esp_err_t WaterControlSettings::load(const ConfigStore& store)
{
    const esp_err_t identity_err = initialize_identity();
    char factory_id[kStrLen];
    std::memcpy(factory_id, device_id, sizeof(factory_id));
    store.get_str("wifi_ssid", wifi_ssid, sizeof(wifi_ssid), wifi_ssid);
    store.get_str("wifi_pass", wifi_password, sizeof(wifi_password), wifi_password);
    store.get_str("mqtt_uri", mqtt_uri, sizeof(mqtt_uri), mqtt_uri);
    store.get_str("mqtt_user", mqtt_user, sizeof(mqtt_user), mqtt_user);
    store.get_str("mqtt_pass", mqtt_password, sizeof(mqtt_password), mqtt_password);
    // The legacy device_id key is intentionally ignored, even when present.
    store.get_str("dev_name", device_name, sizeof(device_name), "WaterControl");

    const uint32_t stored_address = store.get_u32("mtr_addr", meter_slave_addr);
    meter_slave_addr = stored_address >= 1 && stored_address <= 247
        ? static_cast<uint8_t>(stored_address) : WaterControlSettings{}.meter_slave_addr;
    meter_baud = store.get_u32("mtr_baud", meter_baud);
    meter_poll_ms = store.get_u32("mtr_poll", meter_poll_ms);

    leak_guard_enabled = store.get_bool("lk_on", leak_guard_enabled);
    leak_flow_threshold = store.get_float("lk_flow", leak_flow_threshold);
    leak_continuous_min = store.get_u32("lk_mins", leak_continuous_min);
    leak_volume_limit = store.get_float("lk_vol", leak_volume_limit);
    leak_auto_close = store.get_bool("lk_close", leak_auto_close);

    valve_open_on_boot = store.get_bool("vlv_boot", valve_open_on_boot);
    valve_exercise_days = store.get_u32("vlv_exd", valve_exercise_days);
    store.get_str("ota_url", ota_manifest_url, sizeof(ota_manifest_url), ota_manifest_url);

    // Password del portale. Se non ne e' mai stata impostata una si deriva dal
    // MAC: e' stabile fra i riavvii, diversa per ogni dispositivo, e viene
    // stampata nel log di avvio perche' senza di essa il portale non e' usabile.
    store.get_str("adm_pass", admin_password, sizeof(admin_password), "");
    if (admin_password[0] == '\0' && identity_err == ESP_OK) {
        std::snprintf(admin_password, sizeof(admin_password), "wc-%s",
                      device_id + std::strlen(device_id) - 6);
        ESP_LOGW(TAG, "password del portale non impostata, ne uso una derivata dal MAC: %s",
                 admin_password);
    }

    complete = store.get_bool(kValidKey, false);
    if (!complete) {
        ESP_LOGE(TAG, "configurazione non confermata: uso i default sicuri e l'AP di recupero");
        // Do not apply mixed generations of safety/network settings after a
        // power failure. Preserve only portal access (one atomic NVS string).
        char recovery_password[kStrLen];
        std::memcpy(recovery_password, admin_password, sizeof(recovery_password));
        *this = WaterControlSettings{};
        std::memcpy(admin_password, recovery_password, sizeof(admin_password));
        std::snprintf(device_id, sizeof(device_id), "%s", factory_id);
        complete = false;
    }

    sanitize();
    return identity_err;
}

esp_err_t WaterControlSettings::save(ConfigStore& store) const
{
    // Reject invalid names before any NVS write; never silently truncate one.
    if (!valid_device_name(device_name)) return ESP_ERR_INVALID_ARG;
    WaterControlSettings safe = *this;
    safe.sanitize();
    esp_err_t last = ESP_OK;
    const auto keep = [&last](esp_err_t err) {
        if (err != ESP_OK) {
            last = err;
        }
    };

    // Il salvataggio non e' atomico: sono diciassette set_* indipendenti seguiti
    // da un solo commit. Un riavvio nel mezzo (il riavvio differito dell'OTA, un
    // black-out -- e la commutazione di un rele' e' proprio il momento di massimo
    // disturbo) lasciava una configurazione mista, tipicamente SSID nuovo e
    // password vecchia: il dispositivo non si associava piu' e si recuperava solo
    // dall'AP di provisioning, senza che nulla al boot lo segnalasse.
    //
    // La chiave di validita' si azzera PRIMA e si conferma DOPO, ciascuna con il
    // proprio commit: qualunque interruzione la lascia a false e load() lo vede.
    const esp_err_t invalidate_err = store.set_bool(kValidKey, false);
    if (invalidate_err != ESP_OK) return invalidate_err;
    const esp_err_t invalidate_commit = store.commit();
    if (invalidate_commit != ESP_OK) return invalidate_commit;

    keep(store.set_str("wifi_ssid", safe.wifi_ssid));
    keep(store.set_str("wifi_pass", safe.wifi_password));
    keep(store.set_str("mqtt_uri", safe.mqtt_uri));
    keep(store.set_str("mqtt_user", safe.mqtt_user));
    keep(store.set_str("mqtt_pass", safe.mqtt_password));
    keep(store.set_str("dev_name", safe.device_name));

    keep(store.set_u32("mtr_addr", safe.meter_slave_addr));
    keep(store.set_u32("mtr_baud", safe.meter_baud));
    keep(store.set_u32("mtr_poll", safe.meter_poll_ms));

    keep(store.set_bool("lk_on", safe.leak_guard_enabled));
    keep(store.set_float("lk_flow", safe.leak_flow_threshold));
    keep(store.set_u32("lk_mins", safe.leak_continuous_min));
    keep(store.set_float("lk_vol", safe.leak_volume_limit));
    keep(store.set_bool("lk_close", safe.leak_auto_close));

    keep(store.set_bool("vlv_boot", safe.valve_open_on_boot));
    keep(store.set_u32("vlv_exd", safe.valve_exercise_days));
    keep(store.set_str("ota_url", safe.ota_manifest_url));
    keep(store.set_str("adm_pass", safe.admin_password));

    esp_err_t commit_err = store.commit();

    // La validita' si conferma solo se tutto il resto e' andato a buon fine.
    if (last == ESP_OK && commit_err == ESP_OK) {
        keep(store.set_bool(kValidKey, true));
        commit_err = store.commit();
    }
    return last != ESP_OK ? last : commit_err;
}

void WaterControlSettings::log() const
{
    ESP_LOGI(TAG, "device_id=%s nome=%s wifi=%s mqtt=%s", device_id, device_name,
             wifi_configured() ? wifi_ssid : "(non configurato)", mqtt_uri);
    ESP_LOGI(TAG, "contatore: addr=%u baud=%lu poll=%lu ms", static_cast<unsigned>(meter_slave_addr),
             static_cast<unsigned long>(meter_baud), static_cast<unsigned long>(meter_poll_ms));
    ESP_LOGI(TAG, "leak guard: %s soglia=%.3f m3/h continuo=%lu min volume=%.3f m3 autoclose=%s",
             leak_guard_enabled ? "on" : "off", static_cast<double>(leak_flow_threshold),
             static_cast<unsigned long>(leak_continuous_min),
             static_cast<double>(leak_volume_limit), leak_auto_close ? "si" : "no");
    ESP_LOGI(TAG, "esercizio valvola: ogni %lu giorni (0 = disattivato)",
             static_cast<unsigned long>(valve_exercise_days));
}

esp_err_t persist_valve_seized(ConfigStore& store, bool seized)
{
    esp_err_t err = seized ? store.set_u32(kValveSeizedKey, 1) : store.erase(kValveSeizedKey);
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;  // gia' assente
    if (err == ESP_OK) err = store.commit();
    return err;
}

esp_err_t persist_leak_latch(ConfigStore& store, uint8_t reason)
{
    esp_err_t err = reason != 0 ? store.set_u32(kLeakLatchKey, reason) : store.erase(kLeakLatchKey);
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;  // gia' assente
    if (err == ESP_OK) err = store.commit();
    return err;
}

}  // namespace watercontrol
