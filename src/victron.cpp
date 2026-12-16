// MQTT link to the GX device (see victron.h). Uses ESP-IDF's own MQTT client.
// Two ways in: straight to the GX device's broker on the local network (port 1883), or
// through Victron's VRM MQTT servers from anywhere (mqtt<n>.victronenergy.com:8883, TLS,
// VRM email + "Token <access token>"). Topics and keepalive are the same both ways.
#include "victron.h"

#include <atomic>
#include <mutex>

#include "data.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_tls_errors.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mqtt_client.h"
#include "net.h"
#include "victron_ca.h"

static const char* TAG = "victron";

namespace victron {

static std::mutex lock;
static std::mutex clientLock;            // write() from the screen vs. the client being replaced
static Store* store = nullptr;
static esp_mqtt_client_handle_t client = nullptr;
static std::atomic<bool> up{false};      // connected to the broker
static std::string portal;               // in use (from settings, or found)
static std::string statusText = "not set up";
static char lastError[120] = "";
static uint32_t lastMsgMs = 0, lastDataMs = 0;
static std::atomic<bool> subscribed{false};
static std::atomic<bool> viaVrm{false};  // this connection goes through VRM
static std::atomic<uint32_t> subscribedMs{0};
static uint32_t retryAtMs = 0;  // the client couldn't start (no memory): try again at this time
static std::string where;                // "192.168.1.20" or "VRM", for the status text
static uint32_t lastKeepaliveMs = 0, lastFullMs = 0;
// While the screen sleeps the GX's stream is turned off (it is hundreds of messages a minute, and
// the radio receiving them flattens the knob's battery): unsubscribed, and every SIP_EVERY_MS one
// full snapshot (subscribe + full keepalive, SIP_MS long), so Today's totals and the history still add
// up (data.cpp bridges gaps under 5 minutes with the last reading).
static const uint32_t SIP_EVERY_MS = 4 * 60 * 1000, SIP_MS = 10 * 1000;
static std::atomic<bool> quietWanted{false};
static int perSecond[60];                // messages in each of the last 60 seconds
static uint32_t secStamp[60];

std::string status() {
  std::lock_guard<std::mutex> g(lock);
  return statusText;
}
bool connected() { return up; }

int messagesPerMinute() {
  std::lock_guard<std::mutex> g(lock);
  const uint32_t now = millis() / 1000;
  int n = 0;
  for (int i = 0; i < 60; i++)
    if (now - secStamp[i] < 60) n += perSecond[i];
  return n;
}

static void setStatus(const std::string& s) {
  std::lock_guard<std::mutex> g(lock);
  statusText = s;
}

static void setError(const char* e) {
  std::lock_guard<std::mutex> g(lock);
  snprintf(lastError, sizeof lastError, "%s", e);
}

/** Ask the GX to keep publishing; `full` = send everything again (also refreshes values that don't change). */
static std::string portalNow() {
  std::lock_guard<std::mutex> g(lock);
  return portal;
}

bool write(const char* path, float value) {
  if (net::settings().demo) {
    demoSwitch(path, value);
    return true;
  }
  const std::string p = portalNow();
  if (p.empty() || !up) return false;
  char body[40];
  if (value == (float)(int)value) snprintf(body, sizeof body, "{\"value\": %d}", (int)value);
  else snprintf(body, sizeof body, "{\"value\": %g}", (double)value);
  const std::string t = "W/" + p + "/" + path;
  std::lock_guard<std::mutex> g(clientLock);
  if (!client) return false;
  ESP_LOGI(TAG, "%s %s", t.c_str(), body);
  return esp_mqtt_client_publish(client, t.c_str(), body, 0, 0, 0) >= 0;
}

static void keepalive(bool full) {
  const std::string p = portalNow();
  if (!client || p.empty()) return;
  const std::string t = "R/" + p + "/keepalive";
  const char* body = full ? "" : "{ \"keepalive-options\" : [\"suppress-republish\"] }";
  esp_mqtt_client_publish(client, t.c_str(), body, 0, 0, 0);
  lastKeepaliveMs = millis();
  if (full) lastFullMs = lastKeepaliveMs;
}

static void subscribeAll() {
  const std::string p = portalNow();
  if (!client || p.empty() || subscribed) return;
  for (int i = 0; TOPICS[i]; i++) {
    const std::string t = "N/" + p + "/" + TOPICS[i];
    esp_mqtt_client_subscribe(client, t.c_str(), 0);
  }
  subscribed = true;
  subscribedMs = millis();
  ESP_LOGI(TAG, "following GX device %s", p.c_str());
  keepalive(true);
}

/** Stop the stream (the connection stays up; quiet mode). */
static void unsubscribeAll() {
  const std::string p = portalNow();
  if (!client || p.empty() || !subscribed) return;
  for (int i = 0; TOPICS[i]; i++) {
    const std::string t = "N/" + p + "/" + TOPICS[i];
    esp_mqtt_client_unsubscribe(client, t.c_str());
  }
  if (!viaVrm) esp_mqtt_client_unsubscribe(client, "N/+/system/0/Serial");  // the portal id is known by now
  subscribed = false;
  ESP_LOGI(TAG, "quiet: stream off");
}

static void onEvent(void*, esp_event_base_t, int32_t id, void* data) {
  auto* ev = (esp_mqtt_event_handle_t)data;
  switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED: {
      up = true;
      subscribed = false;
      setError("");
      ESP_LOGI(TAG, "connected to %s", viaVrm ? "VRM" : "the GX device");
      // the GX always announces its portal id here, even before a keepalive
      // (only locally: the VRM servers refuse wildcards that wide, and need the portal id anyway)
      if (!viaVrm) esp_mqtt_client_subscribe(client, "N/+/system/0/Serial", 0);
      const std::string p = portalNow();
      setStatus(viaVrm ? "connected to VRM" : p.empty() ? "connected, looking for the system..." : "connected");
      subscribeAll();
      break;
    }
    case MQTT_EVENT_DISCONNECTED:
      if (up) ESP_LOGW(TAG, "disconnected from the GX device");
      up = false;
      subscribed = false;
      break;
    case MQTT_EVENT_ERROR: {
      const esp_mqtt_error_codes_t* e = ev->error_handle;
      if (viaVrm) {
        if (e->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
          if (e->connect_return_code == MQTT_CONNECTION_REFUSE_BAD_USERNAME || e->connect_return_code == MQTT_CONNECTION_REFUSE_NOT_AUTHORIZED)
            setError("VRM refused the log-in: check the VRM email and access token on the phone page.");
          else
            setError("VRM refused the connection.");
        } else if (e->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT) {
          if (e->esp_tls_cert_verify_flags)
            setError("VRM's server failed the certificate check, so the log-in wasn't sent.");
          else if (e->esp_tls_last_esp_err == ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME)
            setError("Can't find VRM's server: is this Wi-Fi connected to the internet?");
          else if (e->esp_tls_last_esp_err == ESP_ERR_MBEDTLS_SSL_SETUP_FAILED || e->esp_tls_stack_err == -0x7F00 /* SSL alloc failed */ ||
                   e->esp_tls_last_esp_err == ESP_ERR_NO_MEM)
            setError("Not enough memory for the secure link to VRM. Restart the screen; if it keeps happening, tell the developer.");
          else {
            // say which error (codes first: Live.error holds 120 characters), so a screen that can't
            // reach VRM while another one can be diagnosed
            char b[120];
            snprintf(b, sizeof b, "Can't reach VRM (tls %x/%d, sock %d): is this Wi-Fi on the internet? Some block port 8883.",
                     (unsigned)e->esp_tls_last_esp_err, e->esp_tls_stack_err, e->esp_transport_sock_errno);
            setError(b);
          }
        }
        break;
      }
      if (e->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
        if (e->connect_return_code == MQTT_CONNECTION_REFUSE_BAD_USERNAME || e->connect_return_code == MQTT_CONNECTION_REFUSE_NOT_AUTHORIZED)
          setError("The GX device wants a password: enter the GX password on the phone page (Local network security).");
        else
          setError("The GX device refused the connection.");
      } else if (e->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT) {
        const int err = e->esp_transport_sock_errno;
        if (err == ECONNREFUSED)
          setError("The GX device is there but MQTT is off: Settings, Integrations, MQTT access.");
        else if (err == EHOSTUNREACH || err == ETIMEDOUT || err == 0)
          setError("No answer from the GX device: check its IP address.");
        else {
          char b[80];
          snprintf(b, sizeof b, "Network error talking to the GX device (%d).", err);
          setError(b);
        }
      }
      break;
    }
    case MQTT_EVENT_DATA: {
      // only whole messages (values are small; a split message is skipped)
      if (ev->current_data_offset != 0 || ev->data_len != ev->total_data_len) break;
      const char* t = ev->topic;
      const int tl = ev->topic_len;
      if (tl < 3 || t[0] != 'N' || t[1] != '/') break;
      const char* slash = (const char*)memchr(t + 2, '/', tl - 2);
      if (!slash) break;
      const std::string id(t + 2, slash - (t + 2));
      const uint32_t now = millis();
      bool found = false;
      {
        std::lock_guard<std::mutex> g(lock);
        const uint32_t sec = now / 1000;
        const int k = sec % 60;
        if (secStamp[k] != sec) secStamp[k] = sec, perSecond[k] = 0;
        perSecond[k]++;
        lastMsgMs = now;
        if (portal.empty()) {
          // first GX device that announces itself (or the one set on the phone page)
          portal = id;
          found = true;
        }
        if (id == portal && store) {
          store->put(slash + 1, tl - (int)(slash + 1 - t), ev->data, ev->data_len, now);
          if (strncmp(slash + 1, "system/0/Serial", 15)) lastDataMs = now;
        }
      }
      if (found) {
        setStatus("connected");
        subscribeAll();
      }
      break;
    }
    default:
      break;
  }
}

static volatile bool pauseWanted = false;
void pause(bool on) { pauseWanted = on; }
void quiet(bool on) { quietWanted = on; }

static void stopClient() {
  if (!client) return;
  std::lock_guard<std::mutex> g(clientLock);
  esp_mqtt_client_stop(client);
  esp_mqtt_client_destroy(client);
  client = nullptr;
  up = false;
  subscribed = false;
}

static void startClient(const Settings& s) {
  stopClient();
  retryAtMs = 0;
  {
    std::lock_guard<std::mutex> g(lock);
    if (store) store->clear();
    portal = s.portalId;
    lastMsgMs = lastDataMs = 0;
  }
  viaVrm = s.link == LINK_VRM;
  if (!gxSetUp(s)) {
    setStatus("not set up");
    return;
  }
  static char clientId[32];
  uint8_t mac[6] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(clientId, sizeof clientId, "victouch-%02x%02x%02x", mac[3], mac[4], mac[5]);
  static std::string host, user, pass;
  esp_mqtt_client_config_t c = {};
  if (viaVrm) {
    // Victron's server for this system, checked against Victron's own certificate authority
    host = vrmBroker(s.portalId);
    user = s.vrmUser;
    pass = "Token " + s.vrmToken;
    c.broker.address.port = 8883;
    c.broker.address.transport = MQTT_TRANSPORT_OVER_SSL;
    c.broker.verification.certificate = VICTRON_CA_PEM;
    where = "VRM";
  } else {
    host = s.host;
    user = s.mqttUser;
    pass = s.mqttPass;
    // MQTT needs a user name with a password; the GX only checks the password
    if (!pass.empty() && user.empty()) user = "victouch";
    c.broker.address.port = s.mqttPort;
    c.broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
    where = s.host;
  }
  c.broker.address.hostname = host.c_str();
  c.credentials.client_id = clientId;
  if (!user.empty()) c.credentials.username = user.c_str();
  if (!pass.empty()) c.credentials.authentication.password = pass.c_str();
  c.session.keepalive = 30;
  c.network.reconnect_timeout_ms = viaVrm ? 10000 : 5000;
  c.network.timeout_ms = viaVrm ? 15000 : 8000;
  c.buffer.size = 2048;
  c.task.stack_size = viaVrm ? 8192 : 6144;  // the TLS handshake needs more
  c.task.priority = 4;
  client = esp_mqtt_client_init(&c);
  if (!client) {
    setStatus("out of memory");
    return;
  }
  esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, onEvent, nullptr);
  if (esp_mqtt_client_start(client) != ESP_OK) {
    // its task couldn't get a stack in internal RAM: say so (it used to sit on "connecting..." for ever)
    char b[120];
    snprintf(b, sizeof b, "Not enough memory to start the link to %s (%u KB free). Trying again...", where.c_str(),
             (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024));
    setError(b);
    setStatus(b);
    ESP_LOGE(TAG, "%s", b);
    esp_mqtt_client_destroy(client);
    client = nullptr;
    retryAtMs = millis() + 15000;
    return;
  }
  setStatus("connecting to " + where + "...");
  ESP_LOGI(TAG, "connecting to %s:%u", host.c_str(), (unsigned)c.broker.address.port);
}

static void task(void*) {
  uint32_t seen = 0, lastHistory = 0;
  bool quietNow = false;
  uint32_t nextSipMs = 0, sipEndMs = 0, wokeMs = 0;
  bool wasDemo = false, wifiUp = false, resume = false;
  std::string host, user, pass, pid, vuser, vtok;
  uint16_t port = 0;
  uint8_t link = 255;
  static Live l;  // 1.6 KB: kept off this task's stack
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    const Settings s = net::settings();
    const uint32_t now = millis();

    if (s.demo) {
      if (!wasDemo) stopClient(), setStatus("demo data");
      wasDemo = true;
      demoFill(l);
      l.updatedMs = now;
      liveSet(l);
      if (now - lastHistory >= 2000) lastHistory = now, data::addReading(l);
      continue;
    }

    // a firmware update is downloading: let it have the memory and the network
    if (pauseWanted) {
      if (client) stopClient(), setStatus("paused while the firmware updates");
      resume = true;
      continue;
    }

    // (re)connect when the GX settings change, after demo mode, once Wi-Fi is up, or after an update was paused
    const bool wifi = net::connected();
    if (net::settingsVersion() != seen || wasDemo || wifi != wifiUp || resume) {
      seen = net::settingsVersion();
      const bool changed = resume || wasDemo || s.host != host || s.mqttPort != port || s.mqttUser != user || s.mqttPass != pass || s.portalId != pid ||
                           s.link != link || s.vrmUser != vuser || s.vrmToken != vtok || (wifi && !wifiUp);
      wasDemo = false;
      resume = false;
      wifiUp = wifi;
      if (changed && wifi) {
        host = s.host, port = s.mqttPort, user = s.mqttUser, pass = s.mqttPass, pid = s.portalId;
        link = s.link, vuser = s.vrmUser, vtok = s.vrmToken;
        startClient(s);
        clearLive(l);
        liveSet(l);
      }
    }
    if (!client && retryAtMs && now >= retryAtMs && wifi) {
      retryAtMs = 0;
      startClient(s);
    }

    // Screen asleep: stream off, a snapshot every few minutes. Awake again: everything at once.
    if (quietWanted) {
      if (!quietNow) quietNow = true, nextSipMs = now + SIP_EVERY_MS, sipEndMs = now;  // stop now
      if (up && !portalNow().empty()) {
        if (subscribed) {
          if (!sipEndMs) sipEndMs = now + SIP_MS;  // (re)connected meanwhile: let this one count as a snapshot
          if ((int32_t)(now - sipEndMs) >= 0) unsubscribeAll(), sipEndMs = 0, nextSipMs = now + SIP_EVERY_MS;
        } else if ((int32_t)(now - nextSipMs) >= 0) {
          subscribeAll();  // with a full keepalive: the GX sends everything once
          sipEndMs = now + SIP_MS;
        }
      }
    } else if (quietNow) {
      quietNow = false;
      wokeMs = now;
      subscribeAll();
    }

    // keep the GX publishing: every 25 s, and everything again every 10 minutes
    if (up && subscribed) {
      if (now - lastFullMs > 10 * 60 * 1000) keepalive(true);
      else if (now - lastKeepaliveMs > 25 * 1000) keepalive(false);
    }

    std::string p;
    uint32_t msg, dat;
    {
      std::lock_guard<std::mutex> g(lock);
      if (store) {
        store->expire(now, 25 * 60 * 1000);
        clearLive(l);  // everything comes from the store, so a device that went away leaves nothing behind
        store->compose(l);
      }
      p = portal;
      msg = lastMsgMs;
      dat = lastDataMs;
      snprintf(l.error, sizeof l.error, "%s", lastError);
    }
    snprintf(l.portal, sizeof l.portal, "%s", p.c_str());
    l.demo = false;
    const bool fresh = up && dat && now - dat < 60000;
    // just woken: keep showing the last snapshot for the second or two the full republish takes
    const bool justWoke = wokeMs && now - wokeMs < 10000 && up && dat;
    l.updatedMs = justWoke && !fresh ? now : dat;
    l.ok = fresh || justWoke;
    const bool vrm = viaVrm;
    if (up && p.empty() && now - msg > 15000) setStatus("connected, but the GX device hasn't said who it is - enter its Portal ID");
    else if (up && !p.empty() && !l.ok && subscribed) setStatus(vrm ? "connected to VRM, waiting for data..." : "connected, waiting for data...");
    else if (l.ok) setStatus(vrm ? "connected through VRM" : "connected");
    else if (!up && client && gxSetUp(s)) setStatus(lastError[0] ? lastError : "connecting to " + where + "...");
    if (!l.ok && !l.error[0]) {
      if (!wifi) snprintf(l.error, sizeof l.error, "not on Wi-Fi");
      else if (!gxSetUp(s)) snprintf(l.error, sizeof l.error, "GX device not set up");
      else if (up && vrm && subscribed && now - subscribedMs > 30000)
        snprintf(l.error, sizeof l.error, "No data from VRM for this system: check the Portal ID, that MQTT access is on, and that the GX is online in VRM.");
      else if (up && quietNow) snprintf(l.error, sizeof l.error, "The screen is asleep: it reads the GX every 4 minutes.");
      else if (up) snprintf(l.error, sizeof l.error, "Connected, but no data yet. Is the system on?");
    }
    liveSet(l);
    if (fresh && now - lastHistory >= 2000) {
      lastHistory = now;
      data::addReading(l);
    }
  }
}

void begin() {
  store = new Store(540);  // in PSRAM; a full system plus 2-4 WattCycle packs with their cells, 14 days a charger
  // 8 KB: compose(), the log, the MQTT client start and the FAT writes of data::addReading all run here.
  // At 6 KB (before 0.4.1) the stack overflowed once Wi-Fi came up, and the screen restarted.
  xTaskCreatePinnedToCore(task, "victron", 8192, nullptr, 2, nullptr, 0);
}

}  // namespace victron
