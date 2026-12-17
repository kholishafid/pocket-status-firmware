#include "BleDebug.h"
#include "Config.h"
#include "Location.h"

#include <ArduinoJson.h>
#include <NimBLEDevice.h>
#include <NimBLEServer.h>
#include <NimBLEUtils.h>
#include <WiFi.h>
#include <esp_bt.h>

String incomingSsid = "";
String incomingPassword = "";
String incomingTemplate = "";
String incomingTemplateMask = "";
volatile bool templatesRequested = false;
volatile bool measureStartRequested = false;
volatile bool measureCancelRequested = false;
volatile bool templateModeRequested = false;
volatile bool requestedTemplateAutoAdvance = false;
volatile bool templateModeQueryRequested = false;

namespace
{
constexpr char BLE_DEVICE_NAME[] = "Pocket Status";
constexpr char BLE_SERVICE_UUID[] = "7b5e0001-4f4f-4f4f-8b5a-000000000001";
constexpr char BLE_COMMAND_UUID[] = "7b5e0002-4f4f-4f4f-8b5a-000000000001";
constexpr char BLE_DATA_UUID[] = "7b5e0003-4f4f-4f4f-8b5a-000000000001";
constexpr char BLE_STATUS_UUID[] = "7b5e0004-4f4f-4f4f-8b5a-000000000001";
constexpr unsigned long BLE_COMMAND_POLL_INTERVAL = 20UL;

enum class PendingCommand
{
  NONE,
  SCAN_WIFI,
  GET_STATUS,
  SET_WIFI,
  SET_TEMPLATE,
  INVALID_TEMPLATE_MODE,
  SET_LOCATION,
  INVALID_LOCATION,
  GET_LOCATION,
  UNKNOWN
};

// Data lokasi sementara dari Flutter, diproses di loop utama.
double incomingLatitude = 0.0;
double incomingLongitude = 0.0;
String incomingLocationName = "";

NimBLECharacteristic *commandCharacteristic = nullptr;
NimBLECharacteristic *dataCharacteristic = nullptr;
NimBLECharacteristic *statusCharacteristic = nullptr;
volatile PendingCommand pendingCommand = PendingCommand::NONE;
unsigned long lastCommandPoll = 0;
uint32_t scanId = 0;
bool scanSessionActive = false;
int16_t sentNetworkCount = 0;

// Live Monitor: dikendalikan aplikasi lewat perintah set_live / get_live.
volatile bool liveMonitorOn = false;
volatile bool liveStateDirty = false;

bool notificationsEnabled(NimBLECharacteristic *characteristic)
{
  return characteristic != nullptr;
}

bool sendRawData(const String &payload)
{
  if (dataCharacteristic == nullptr || !notificationsEnabled(dataCharacteristic))
  {
    return false;
  }

  const uint16_t mtu = NimBLEDevice::getMTU();
  const size_t maxPayload = mtu > 3 ? mtu - 3 : 0;
  if (payload.length() > maxPayload)
  {
    return false;
  }

  dataCharacteristic->setValue(payload.c_str());
  dataCharacteristic->notify();
  return true;
}

bool sendMtuError(size_t required, size_t available)
{
  JsonDocument document;
  document["event"] = "error";
  document["code"] = "mtu_too_small";
  document["required"] = required;
  document["available"] = available;

  String payload;
  serializeJson(document, payload);
  if (sendRawData(payload))
  {
    return false;
  }

  return sendRawData("{\"event\":\"error\"}");
}

bool sendEvent(JsonDocument &document)
{
  String payload;
  serializeJson(document, payload);

  const uint16_t mtu = NimBLEDevice::getMTU();
  const size_t maxPayload = mtu > 3 ? mtu - 3 : 0;
  if (payload.length() > maxPayload)
  {
    sendMtuError(payload.length(), maxPayload);
    return false;
  }

  return sendRawData(payload);
}

void setStatus(const char *state)
{
  if (statusCharacteristic == nullptr)
  {
    return;
  }

  JsonDocument document;
  document["event"] = "status";
  document["state"] = state;
  document["wifi_connected"] = WiFi.status() == WL_CONNECTED;

  String payload;
  serializeJson(document, payload);
  statusCharacteristic->setValue(payload.c_str());

  const uint16_t mtu = NimBLEDevice::getMTU();
  if (payload.length() <= (mtu > 3 ? mtu - 3 : 0) &&
      notificationsEnabled(statusCharacteristic))
  {
    statusCharacteristic->notify();
  }
}

class CommandCallbacks : public NimBLECharacteristicCallbacks
{
public:
  void onWrite(
      NimBLECharacteristic *characteristic,
      NimBLEConnInfo &) override
  {
    String payload = characteristic->getValue().c_str();
    payload.trim();

    // Coba parsing payload sebagai JSON dari Flutter
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, payload);

    if (!error) {
      String action = doc["action"].as<String>();
      
      if (action == "set_wifi") {
        incomingSsid = doc["ssid"].as<String>();
        incomingPassword = doc["pass"].as<String>();
        pendingCommand = PendingCommand::SET_WIFI;
      } 
      else if (action == "set_template") {
        incomingTemplate = doc["id"].as<String>();
        pendingCommand = PendingCommand::SET_TEMPLATE;
      }
      else if (action == "set_location") {
        const bool validLat =
            doc["lat"].is<double>() || doc["lat"].is<long>() || doc["lat"].is<int>();
        const bool validLon =
            doc["lon"].is<double>() || doc["lon"].is<long>() || doc["lon"].is<int>();

        if (!validLat || !validLon) {
          pendingCommand = PendingCommand::INVALID_LOCATION;
        } else {
          incomingLatitude = doc["lat"].as<double>();
          incomingLongitude = doc["lon"].as<double>();
          incomingLocationName = doc["name"].as<String>();
          if (incomingLocationName.isEmpty()) {
            incomingLocationName = doc["city"].as<String>();
          }
          pendingCommand = PendingCommand::SET_LOCATION;
        }
      }
      else if (action == "get_location") {
        pendingCommand = PendingCommand::GET_LOCATION;
      }
      else if (action == "start_measure") {
        measureStartRequested = true;
      }
      else if (action == "cancel_measure") {
        measureCancelRequested = true;
      }
      else if (action == "set_live") {
        liveMonitorOn = doc["on"] | false;
        liveStateDirty = true;
      }
      else if (action == "get_live") {
        liveStateDirty = true;
      }
      else if (action == "set_templates") {
        String csv = "";
        JsonArray list = doc["enabled"].as<JsonArray>();
        for (JsonVariant item : list) {
          if (csv.length() > 0) csv += ",";
          csv += item.as<String>();
        }
        incomingTemplateMask = csv.length() > 0 ? csv : String("-");
      }
      else if (action == "get_templates") {
        templatesRequested = true;
      }
      else if (action == "set_template_mode") {
        const String mode = doc["mode"].as<String>();
        if (mode == "auto" || mode == "manual") {
          requestedTemplateAutoAdvance = mode == "auto";
          templateModeRequested = true;
        } else {
          pendingCommand = PendingCommand::INVALID_TEMPLATE_MODE;
        }
      }
      else if (action == "get_template_mode") {
        templateModeQueryRequested = true;
      }
      else if (action == "scan_wifi") pendingCommand = PendingCommand::SCAN_WIFI;
      else if (action == "get_status") pendingCommand = PendingCommand::GET_STATUS;
      else pendingCommand = PendingCommand::UNKNOWN;
    } 
    else {
      // Fallback: Kalau Flutter ngirim teks biasa (bukan JSON)
      if (payload == "SCAN_WIFI") pendingCommand = PendingCommand::SCAN_WIFI;
      else if (payload == "GET_STATUS") pendingCommand = PendingCommand::GET_STATUS;
      else pendingCommand = PendingCommand::UNKNOWN;
    }
  }
};

void sendError(const char *code, const char *message)
{
  JsonDocument document;
  document["event"] = "error";
  document["code"] = code;
  document["message"] = message;
  sendEvent(document);
}

void sendScanStart()
{
  JsonDocument document;
  document["event"] = "scan_start";
  document["scan_id"] = scanId;
  sendEvent(document);
}

bool sendNetworkResult(const WifiNetwork &network, int16_t index, int16_t total)
{
  JsonDocument document;
  document["event"] = "wifi_result";
  document["scan_id"] = scanId;
  document["index"] = index;
  document["total"] = total;
  document["ssid"] = network.ssid;
  document["rssi"] = network.rssi;
  document["channel"] = network.channel;
  document["security"] = network.security;
  return sendEvent(document);
}

void sendScanComplete(int16_t total)
{
  JsonDocument document;
  document["event"] = "scan_complete";
  document["scan_id"] = scanId;
  document["total"] = total;
  sendEvent(document);
}

void processLiveState()
{
  if (!liveStateDirty)
  {
    return;
  }
  liveStateDirty = false;

  JsonDocument document;
  document["event"] = "live_state";
  document["on"] = (bool)liveMonitorOn;
  sendEvent(document);
}

void processCommand(WifiScanner &wifiScanner)
{
  PendingCommand command = pendingCommand;
  pendingCommand = PendingCommand::NONE;

  if (command == PendingCommand::NONE) return;

  // -- SET WIFI --
  // Koneksi aktualnya dikerjakan main.cpp lewat requestWifiChange()
  // (dengan rollback ke Wi-Fi lama kalau gagal).
  if (command == PendingCommand::SET_WIFI) {
    // Beri tahu aplikasi Flutter bahwa ESP32 menerima perintah ganti Wi-Fi
    JsonDocument document;
    document["event"] = "wifi_connecting";
    document["ssid"] = incomingSsid;
    sendEvent(document);
    
    Serial.println("Menerima Wi-Fi Baru dari Flutter: " + incomingSsid);
    return;
  }

  // -- LOGIKA BARU: SET TEMPLATE --
  if (command == PendingCommand::SET_TEMPLATE) {
    JsonDocument document;
    document["event"] = "template_changed";
    document["template_id"] = incomingTemplate;
    sendEvent(document);
    
    // NOTE: Logika render layar akan kita hubungkan ke TemplateController.cpp nanti
    Serial.println("Ganti Template ke: " + incomingTemplate);
    return;
  }

  if (command == PendingCommand::SET_LOCATION) {
    if (!setLocation(
            incomingLatitude,
            incomingLongitude,
            incomingLocationName.c_str())) {
      sendError(
          "invalid_location",
          "lat must be -90..90 and lon must be -180..180");
      return;
    }

    const LocationData &location = currentLocation();
    JsonDocument document;
    document["event"] = "location_updated";
    document["lat"] = location.latitude;
    document["lon"] = location.longitude;
    document["name"] = location.name;
    sendEvent(document);

    Serial.printf(
        "Lokasi diupdate dari aplikasi: %.6f, %.6f (%s)\n",
        location.latitude,
        location.longitude,
        location.name);
    return;
  }

  if (command == PendingCommand::GET_LOCATION) {
    const LocationData &location = currentLocation();
    JsonDocument document;
    document["event"] = "location";
    document["lat"] = location.latitude;
    document["lon"] = location.longitude;
    document["name"] = location.name;
    sendEvent(document);
    return;
  }

  if (command == PendingCommand::INVALID_LOCATION) {
    sendError(
        "invalid_location",
        "lat and lon are required numbers");
    return;
  }

  // -- GET STATUS & SCAN --
  if (command == PendingCommand::GET_STATUS)
  {
    const bool connected = WiFi.status() == WL_CONNECTED;

    setStatus(scanSessionActive ? "scanning" : "idle");
    JsonDocument document;
    document["event"] = "status";
    document["state"] = scanSessionActive ? "scanning" : "idle";
    document["wifi_connected"] = connected;
    document["ssid"] = connected ? WiFi.SSID() : String("");
    document["ip"] = connected ? WiFi.localIP().toString() : String("");
    document["scan_id"] = scanId;
    sendEvent(document);
    return;
  }

  if (command == PendingCommand::UNKNOWN)
  {
    sendError("unknown_command", "Kirim format JSON yang valid!");
    return;
  }

  if (command == PendingCommand::INVALID_TEMPLATE_MODE)
  {
    sendError("invalid_template_mode", "Mode must be 'auto' or 'manual'");
    return;
  }

  if (!notificationsEnabled(dataCharacteristic))
  {
    setStatus("waiting_for_notifications");
    return;
  }

  if (scanSessionActive || wifiScanner.isScanning())
  {
    sendError("busy", "A Wi-Fi scan is already running");
    return;
  }

  if (!wifiScanner.startScan())
  {
    sendError("scan_start_failed", "Wi-Fi scan could not be started");
    return;
  }

  scanId++;
  scanSessionActive = true;
  sentNetworkCount = 0;
  setStatus("scanning");
  sendScanStart();
}
}

void notifyWifiChange(
    const char *state,
    const String &ssid,
    const String &previousSsid)
{
  JsonDocument document;
  document["event"] = "wifi_change";
  document["state"] = state;
  document["ssid"] = ssid;
  document["previous_ssid"] = previousSsid;
  sendEvent(document);
}

bool isLiveMonitorOn()
{
  return liveMonitorOn;
}

bool isBleConnected()
{
  NimBLEServer *server = NimBLEDevice::getServer();
  return server != nullptr && server->getConnectedCount() > 0;
}

bool bleSendJson(const String &payload)
{
  return sendRawData(payload);
}

void notifyTemplates(const String &enabledCsv, const char *currentName)
{
  JsonDocument document;
  document["event"] = "templates";

  JsonArray list = document["enabled"].to<JsonArray>();
  int start = 0;
  while (start <= (int)enabledCsv.length())
  {
    const int comma = enabledCsv.indexOf(',', start);
    const String item = (comma < 0)
                            ? enabledCsv.substring(start)
                            : enabledCsv.substring(start, comma);
    if (item.length() > 0)
    {
      list.add(item);
    }
    if (comma < 0)
    {
      break;
    }
    start = comma + 1;
  }

  document["current"] = currentName;
  sendEvent(document);
}

void notifyTemplateMode(bool autoAdvanceEnabled)
{
  JsonDocument document;
  document["event"] = "template_mode";
  document["mode"] = autoAdvanceEnabled ? "auto" : "manual";
  document["auto_advance"] = autoAdvanceEnabled;
  document["interval_seconds"] =
      TEMPLATE_AUTO_ADVANCE_INTERVAL_MS / 1000UL;
  sendEvent(document);
}

void initBleDebug()
{
  esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT);
  NimBLEDevice::init(BLE_DEVICE_NAME);

  // MTU besar supaya notifikasi JSON tidak ditolak (mtu_too_small).
  NimBLEDevice::setMTU(517);

  NimBLEServer *server = NimBLEDevice::createServer();
  server->advertiseOnDisconnect(true);
  NimBLEService *service = server->createService(BLE_SERVICE_UUID);

  commandCharacteristic = service->createCharacteristic(
      BLE_COMMAND_UUID,
      NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  commandCharacteristic->setCallbacks(new CommandCallbacks());
    commandCharacteristic
      ->createDescriptor("2901", NIMBLE_PROPERTY::READ, 32)
      ->setValue("Command");

  dataCharacteristic = service->createCharacteristic(
      BLE_DATA_UUID,
      NIMBLE_PROPERTY::NOTIFY);
    dataCharacteristic
      ->createDescriptor("2901", NIMBLE_PROPERTY::READ, 32)
      ->setValue("WiFi scan data");

  statusCharacteristic = service->createCharacteristic(
      BLE_STATUS_UUID,
      NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
    statusCharacteristic
      ->createDescriptor("2901", NIMBLE_PROPERTY::READ, 32)
      ->setValue("Status");

  server->start();

  NimBLEAdvertising *advertising = NimBLEDevice::getAdvertising();
  advertising->setName(BLE_DEVICE_NAME);
  advertising->addServiceUUID(service->getUUID());
  advertising->enableScanResponse(true);
  const bool advertisingStarted = advertising->start();

  setStatus("idle");
  Serial.printf(
      "BLE debug server %s\n",
      advertisingStarted ? "started" : "failed to start");
}

void updateBleDebug(WifiScanner &wifiScanner)
{
  processLiveState();
  processCommand(wifiScanner);

  const unsigned long now = millis();
  if (now - lastCommandPoll < BLE_COMMAND_POLL_INTERVAL)
  {
    return;
  }
  lastCommandPoll = now;

  wifiScanner.update();
  if (!scanSessionActive || !wifiScanner.isComplete())
  {
    return;
  }

  if (wifiScanner.hasError())
  {
    sendError("scan_failed", "Wi-Fi scan did not complete");
    scanSessionActive = false;
    setStatus("idle");
    return;
  }

  WifiNetwork network;
  if (wifiScanner.nextNetwork(network))
  {
    if (!sendNetworkResult(
            network,
            sentNetworkCount,
            wifiScanner.resultCount()))
    {
      scanSessionActive = false;
      setStatus("idle");
      return;
    }

    sentNetworkCount++;
    return;
  }

  sendScanComplete(wifiScanner.resultCount());
  scanSessionActive = false;
  setStatus("idle");
}
