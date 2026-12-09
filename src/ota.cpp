#include "ota.h"

#include <mutex>

#include "compat.h"
#include "esp_attr.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"
#include "ota_verify.h"
#include "victron.h"

#ifndef EH_VERSION
#define EH_VERSION "0.0.0"
#endif

static const char* TAG = "ota";

namespace ota {

// Each screen has its own update file, so it is only ever offered firmware built for it.
#ifdef GC_BRIDGE
const char* const DEFAULT_URL = "https://mrdinte.github.io/victron_esp_display/firmware/bridge/ota.json";
#elif defined(GC_KNOB18)
const char* const DEFAULT_URL = "https://mrdinte.github.io/victron_esp_display/firmware/knob18/ota.json";
#elif defined(GC_40)
const char* const DEFAULT_URL = "https://mrdinte.github.io/victron_esp_display/firmware/40/ota.json";
#elif defined(GC_43)
const char* const DEFAULT_URL = "https://mrdinte.github.io/victron_esp_display/firmware/43/ota.json";
#else
const char* const DEFAULT_URL = "https://mrdinte.github.io/victron_esp_display/firmware/ota.json";
#endif

static std::mutex lock;
static Status st;
static std::string latestUrl;  // firmware file for `st.latest`
static volatile bool busy = false;
static volatile bool checkRequested = true;  // check once as soon as Wi-Fi is up
static volatile bool installRequested = false;  // run by the checker task, which already has its memory
static std::string installUrl;

// One update being written (from the phone upload or the online download).
static esp_ota_handle_t wHandle = 0;
static const esp_partition_t* wPart = nullptr;
static size_t wSize = 0, wDone = 0;

// What an online update was doing, kept through a crash or watchdog restart (RTC memory
// survives those, not a power cut), so after the restart the screen can say what went wrong.
static constexpr uint32_t CRUMB_MAGIC = 0x56540000u;
enum Step { STEP_NONE, STEP_CONNECT, STEP_DOWNLOAD, STEP_CHECK, STEP_RESTART };
RTC_NOINIT_ATTR static uint32_t crumb;  // CRUMB_MAGIC | step << 8 | percent
static void crumbSet(int step, int pct) { crumb = CRUMB_MAGIC | (uint32_t)step << 8 | (uint32_t)(pct & 0xFF); }

/** Why the screen last restarted, when it wasn't asked to: "" for a normal start. */
static const char* restartWhy(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_PANIC: return "it crashed";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "it froze (watchdog)";
    case ESP_RST_BROWNOUT: return "the power dipped (brownout) - try a better USB power supply or cable";
    default: return "";
  }
}

static void set(State s, int pct, const std::string& msg) {
  std::lock_guard<std::mutex> g(lock);
  st.state = s;
  st.percent = pct;
  if (!msg.empty()) st.message = msg;
}

static void setProblem(const std::string& p) {
  std::lock_guard<std::mutex> g(lock);
  st.problem = p;
}

Status status() {
  std::lock_guard<std::mutex> g(lock);
  return st;
}

/** Compare dotted versions numerically: 0.10.0 > 0.9.3. */
static int cmpVersion(const std::string& a, const std::string& b) {
  int x[3] = {0, 0, 0}, y[3] = {0, 0, 0};
  sscanf(a.c_str(), "%d.%d.%d", &x[0], &x[1], &x[2]);
  sscanf(b.c_str(), "%d.%d.%d", &y[0], &y[1], &y[2]);
  for (int i = 0; i < 3; i++)
    if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
  return 0;
}

bool showDot() {
  const State s = status().state;
  return updateAvailable() && s != State::Downloading && s != State::Writing && s != State::Done;
}

bool updateAvailable() {
  std::lock_guard<std::mutex> g(lock);
  return !st.latest.empty() && cmpVersion(st.latest, EH_VERSION) > 0;
}

void checkNow() { checkRequested = true; }

// ---- writing an update (shared by upload and download) --------------------------------
static bool writeBegin(size_t size, std::string& err) {
  wPart = esp_ota_get_next_update_partition(nullptr);
  if (!wPart) {
    err = "this screen's flash isn't set up for updates - install version 0.5.0 or later over USB once";
    return false;
  }
  if (size < 100000 || size > wPart->size) {
    err = "that doesn't look like a VicTouch firmware file (wrong size)";
    return false;
  }
  // Erase as it goes (sector by sector while writing) rather than all 1.7 MB
  // up front, which took ~20 s with the progress stuck at 0%.
  const esp_err_t e = esp_ota_begin(wPart, OTA_WITH_SEQUENTIAL_WRITES, &wHandle);
  if (e != ESP_OK) {
    err = std::string("can't start the update: ") + esp_err_to_name(e);
    return false;
  }
  wSize = size;
  wDone = 0;
  return true;
}

static bool writeChunk(const void* data, size_t len, std::string& err) {
  if (wDone == 0 && len > 0 && ((const uint8_t*)data)[0] != 0xE9) {
    err = "that isn't a firmware file (use the file ending in -app.bin)";
    return false;
  }
  if (wDone + len > wSize) {
    err = "the file is longer than it said";
    return false;
  }
  const esp_err_t e = esp_ota_write(wHandle, data, len);
  if (e != ESP_OK) {
    err = std::string("write failed: ") + esp_err_to_name(e);
    return false;
  }
  wDone += len;
  return true;
}

static void writeAbort() {
  if (wHandle) esp_ota_abort(wHandle);
  wHandle = 0;
}

/** Finish, check the signature, and only then make it the version to start next. */
static bool writeEnd(std::string& err) {
  if (wDone != wSize) {
    writeAbort();
    err = "the file was cut off";
    return false;
  }
  esp_err_t e = esp_ota_end(wHandle);
  wHandle = 0;
  if (e != ESP_OK) {
    err = e == ESP_ERR_OTA_VALIDATE_FAILED ? "the file is damaged or not for this screen" : std::string(esp_err_to_name(e));
    return false;
  }
  if (!verifySigned(wPart, wDone, err)) {
    ESP_LOGW(TAG, "rejected update: %s", err.c_str());
    return false;
  }
  // The version is read from inside the signed file, so it can't be faked. Refuse older
  // releases, so nobody can put back an old version with a problem that has since been fixed.
  esp_app_desc_t d = {};
  // Firmware for the other screen (7" or round) is signed too, but would leave this one blank:
  // the project name stamped into the build ("victouch", "victouch-43", "victouch-knob18") must match ours.
  if (esp_ota_get_partition_description(wPart, &d) == ESP_OK && strncmp(d.project_name, esp_app_get_description()->project_name, sizeof d.project_name) != 0) {
    err = std::string("that firmware is for a different screen (") + d.project_name + "), so it won't be installed";
    ESP_LOGW(TAG, "rejected update: %s", err.c_str());
    return false;
  }
  if (esp_ota_get_partition_description(wPart, &d) != ESP_OK || !strchr(d.version, '.') || cmpVersion(d.version, EH_VERSION) < 0) {
    err = std::string("that is an older version (") + d.version + ") than this screen's " EH_VERSION ", so it won't be installed";
    ESP_LOGW(TAG, "rejected update: %s", err.c_str());
    return false;
  }
  e = esp_ota_set_boot_partition(wPart);
  if (e != ESP_OK) {
    err = esp_err_to_name(e);
    return false;
  }
  return true;
}

// ---- manifest -----------------------------------------------------------------------
static std::string jsonString(const std::string& body, const char* key) {
  const std::string k = std::string("\"") + key + "\"";
  size_t p = body.find(k);
  if (p == std::string::npos) return "";
  p = body.find(':', p);
  if (p == std::string::npos) return "";
  p = body.find('"', p);
  if (p == std::string::npos) return "";
  const size_t e = body.find('"', p + 1);
  return e == std::string::npos ? "" : body.substr(p + 1, e - p - 1);
}

static std::string updateUrl() {
  const std::string u = net::settings().updateUrl;
  // the repository was renamed (2026-12-09) and Pages doesn't follow: a typed old address gets the normal one
  return u.empty() || u.find("/victron_touch_esp32_s3/") != std::string::npos ? DEFAULT_URL : u;
}

static esp_err_t lastOpenErr = ESP_OK;

/** Why a connection failed, for the screen and the phone page. */
static std::string connectProblem() {
  char b[140];
  snprintf(b, sizeof b, "%s; %u KB memory free, largest block %u KB", esp_err_to_name(lastOpenErr),
           (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
           (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
  return b;
}

/** Open an HTTPS GET, following a few redirects. Returns the status code (or -1). */
static int openGet(esp_http_client_handle_t c) {
  for (int i = 0; i < 4; i++) {
    lastOpenErr = esp_http_client_open(c, 0);
    if (lastOpenErr != ESP_OK) return -1;
    esp_http_client_fetch_headers(c);
    const int code = esp_http_client_get_status_code(c);
    if (code != 301 && code != 302 && code != 303 && code != 307 && code != 308) return code;
    esp_http_client_flush_response(c, nullptr);
    esp_http_client_close(c);
    if (esp_http_client_set_redirection(c) != ESP_OK) return code;
  }
  return -1;
}

static esp_http_client_handle_t client(const std::string& url) {
  esp_http_client_config_t cfg = {};
  cfg.url = url.c_str();
  cfg.crt_bundle_attach = esp_crt_bundle_attach;  // HTTPS, certificate checked
  cfg.timeout_ms = 15000;
  cfg.buffer_size = 4096;
  return esp_http_client_init(&cfg);
}

/** Fetch the update description: {"version": "0.6.0", "url": "victouch-7b-0.1.0-app.bin"}. */
static bool fetchManifest(std::string& version, std::string& url, std::string& err) {
  const std::string manifest = updateUrl();
  if (manifest.rfind("https://", 0) != 0) {
    err = "the update address must start with https://";
    return false;
  }
  esp_http_client_handle_t c = client(manifest);
  if (!c) {
    err = "out of memory";
    return false;
  }
  std::string body;
  bool ok = false;
  const int code = openGet(c);
  if (code == 200) {
    char buf[256];
    int n;
    while ((n = esp_http_client_read(c, buf, sizeof buf)) > 0 && body.size() < 4096) body.append(buf, n);
    version = jsonString(body, "version");
    url = jsonString(body, "url");
    ok = !version.empty() && !url.empty();
    if (!ok) err = "the update file doesn't look right";
  } else if (code < 0) {
    err = "can't connect to the update site (" + connectProblem() + ")";
  } else {
    err = "update address answered " + std::to_string(code);
  }
  esp_http_client_close(c);
  esp_http_client_cleanup(c);
  if (ok && url.rfind("https://", 0) != 0) {
    if (url.find("://") != std::string::npos) {
      err = "updates must come over https";
      return false;
    }
    url = manifest.substr(0, manifest.rfind('/') + 1) + url;  // relative to the manifest
  }
  return ok;
}

static void runInstall(const std::string& url);

// How often to look for a newer version: every hour, and 5 minutes after a failed look.
static constexpr uint32_t CHECK_EVERY_MS = 3600UL * 1000;
static constexpr uint32_t RETRY_MS = 5UL * 60 * 1000;

static void checkerTask(void*) {
  bool confirmed = false;
  bool wasOnline = false;
  uint32_t lastCheck = 0, nextWait = CHECK_EVERY_MS;
  for (;;) {
    // Look again whenever Wi-Fi comes back.
    const bool online = net::connected();
    if (online && !wasOnline) checkRequested = true;
    wasOnline = online;
    // Confirm this firmware once it has been running fine for 20 s (screen up,
    // tasks running), so the bootloader won't go back to the previous version.
    if (!confirmed && millis() > 20000) {
      confirmed = true;
      esp_ota_img_states_t s;
      if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &s) == ESP_OK && s == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(TAG, "new firmware %s confirmed", EH_VERSION);
      }
    }
    if (installRequested) {
      installRequested = false;
      std::string url;
      {
        std::lock_guard<std::mutex> g(lock);
        url = installUrl;
      }
      runInstall(url);
    }
    const bool due = checkRequested || (lastCheck && millis() - lastCheck > nextWait);
    if (due && !busy && net::connected()) {
      checkRequested = false;
      lastCheck = millis() | 1;
      set(State::Checking, 0, "");
      std::string v, u, err;
      if (fetchManifest(v, u, err)) {
        {
          std::lock_guard<std::mutex> g(lock);
          st.latest = v;
          latestUrl = u;
        }
        nextWait = CHECK_EVERY_MS;
        const bool newer = cmpVersion(v, EH_VERSION) > 0;
        set(State::Idle, 0, newer ? "Version " + v + " is available" : "Up to date");
        ESP_LOGI(TAG, "online: %s (%s)", v.c_str(), newer ? "newer" : "not newer");
      } else {
        nextWait = RETRY_MS;
        set(State::Idle, 0, "Couldn't check for updates: " + err);
        ESP_LOGW(TAG, "check failed: %s", err.c_str());
      }
    }
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

void begin() {
  const esp_reset_reason_t reason = esp_reset_reason();
  const char* why = restartWhy(reason);
  const uint32_t c = crumb;
  crumb = 0;
  const int step = (c & 0xFFFF0000u) == CRUMB_MAGIC ? (int)((c >> 8) & 0xFF) : STEP_NONE, pct = (int)(c & 0xFF);
  char b[240];
  // Did a newer version fail to start, so the bootloader went back to this one?
  const esp_partition_t* bad = esp_ota_get_last_invalid_partition();
  esp_app_desc_t d;
  // (only versions stamped by 0.6.7 and later look like "1.2.3")
  if (bad && esp_ota_get_partition_description(bad, &d) == ESP_OK && strchr(d.version, '.') && d.version[0] >= '0' &&
      d.version[0] <= '9' && cmpVersion(d.version, EH_VERSION) > 0) {
    snprintf(b, sizeof b, "Version %s was installed but didn't start properly%s%s, so the screen went back to %s.", d.version,
             *why ? ": " : "", why, EH_VERSION);
    set(State::Failed, 0, b);
    setProblem(b);
    ESP_LOGW(TAG, "%s", b);
  } else if (step >= STEP_CONNECT && step <= STEP_CHECK) {
    // it restarted in the middle of an online update
    static const char* const WHAT[] = {"", "connecting", "downloading", "checking the file"};
    char at[16] = "";
    if (step == STEP_DOWNLOAD) snprintf(at, sizeof at, " at %d%%", pct);
    snprintf(b, sizeof b, "The screen restarted while installing the update (%s%s)%s%s. This version keeps running.", WHAT[step], at,
             *why ? ": " : "", *why ? why : "");
    set(State::Failed, 0, b);
    setProblem(b);
    ESP_LOGW(TAG, "%s", b);
  } else if (*why) {
    snprintf(b, sizeof b, "The screen restarted by itself last time: %s.", why);
    set(State::Idle, 0, b);
    setProblem(b);
    ESP_LOGW(TAG, "%s", b);
  }
  // a big stack: the update download runs here too (TLS, flash writes)
  if (xTaskCreate(checkerTask, "ota", 12288, nullptr, 1, nullptr) != pdPASS) ESP_LOGE(TAG, "no memory for the update checker");
}

// ---- online install -----------------------------------------------------------------
static bool download(const std::string& url, std::string& err) {
  esp_http_client_handle_t c = client(url);
  if (!c) {
    err = "out of memory";
    return false;
  }
  bool ok = false;
  set(State::Downloading, 0, "Connecting to the update site...");
  const int code = openGet(c);
  const int64_t len = esp_http_client_get_content_length(c);
  if (code == 200) set(State::Downloading, 0, "Downloading update...");
  if (code != 200) {
    err = code < 0 ? "can't connect to the update site (" + connectProblem() + ")" : "update download answered " + std::to_string(code);
  } else if (len <= 0) {
    err = "the update server didn't say how big the file is";
  } else if (writeBegin((size_t)len, err)) {
    char* buf = (char*)malloc(4096);
    ok = buf != nullptr;
    if (!ok) err = "out of memory";
    while (ok && wDone < wSize) {
      const int n = esp_http_client_read(c, buf, 4096);
      if (n <= 0) {
        ok = false;
        err = "the download was cut off";
        break;
      }
      ok = writeChunk(buf, n, err);
      const int pct = (int)(wDone * 100 / wSize);
      crumbSet(STEP_DOWNLOAD, pct);
      set(State::Downloading, pct, "");
    }
    free(buf);
    crumbSet(STEP_CHECK, 100);
    if (ok) ok = writeEnd(err);
    else writeAbort();
  }
  esp_http_client_close(c);
  esp_http_client_cleanup(c);
  return ok;
}

static void runInstall(const std::string& url) {
  // Let the download have the memory and the network: the GX connection (a second TLS
  // connection when it goes through VRM) waits until the update is done.
  victron::pause(true);
  crumbSet(STEP_CONNECT, 0);
  vTaskDelay(pdMS_TO_TICKS(1500));
  ESP_LOGI(TAG, "installing %s: %u KB internal free (largest %u KB), stack left %u", url.c_str(),
           (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
           (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
  std::string err;
  const bool ok = download(url, err);
  if (ok) {
    crumbSet(STEP_RESTART, 100);
    set(State::Done, 100, "Update installed. Restarting...");
    ESP_LOGI(TAG, "online update installed, restarting");
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
  }
  crumb = 0;
  victron::pause(false);
  set(State::Failed, 0, "Update failed: " + err + ". The current version keeps running.");
  setProblem("Update failed: " + err);
  ESP_LOGE(TAG, "online update failed: %s", err.c_str());
  busy = false;
}

bool installOnline(std::string& err) {
  if (busy) {
    err = "an update is already running";
    return false;
  }
  std::string url;
  {
    std::lock_guard<std::mutex> g(lock);
    if (st.latest.empty() || cmpVersion(st.latest, EH_VERSION) <= 0) {
      err = "no newer version found yet - check for updates first";
      return false;
    }
    url = latestUrl;
  }
  busy = true;
  setProblem("");
  set(State::Downloading, 0, "Starting update...");
  {
    std::lock_guard<std::mutex> g(lock);
    installUrl = url;
  }
  installRequested = true;  // picked up by the checker task within a second
  return true;
}

// ---- upload from the phone page ----------------------------------------------------
bool uploadBegin(size_t size, std::string& err) {
  if (busy) {
    err = "an update is already running";
    return false;
  }
  if (!writeBegin(size, err)) return false;
  busy = true;
  setProblem("");
  victron::pause(true);  // more memory for the web server while the file comes in
  set(State::Writing, 0, "Writing update...");
  return true;
}

bool uploadWrite(const void* data, size_t len, std::string& err) {
  if (!writeChunk(data, len, err)) return false;
  set(State::Writing, (int)(wDone * 100 / (wSize ? wSize : 1)), "");
  return true;
}

bool uploadEnd(std::string& err) {
  const bool ok = writeEnd(err);
  busy = false;
  if (!ok) {
    victron::pause(false);
    set(State::Failed, 0, "Update failed: " + err + ". The current version keeps running.");
    return false;
  }
  set(State::Done, 100, "Update installed. Restarting...");
  return true;
}

void uploadAbort() {
  writeAbort();
  busy = false;
  victron::pause(false);
  set(State::Failed, 0, "Update cancelled. The current version keeps running.");
}

}  // namespace ota
