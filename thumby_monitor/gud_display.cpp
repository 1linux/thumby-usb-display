#include "gud_display.h"

#include <Arduino.h>
#include <USB.h>
#include <tusb.h>
#include <device/usbd_pvt.h>

// The USB callbacks run in the core's USB interrupt or inside Keyboard calls.
// They only change memory and flags, the OLED is accessed exclusively from
// loop().

namespace {

// ---- Protocol (values from drm/gud.h, all little endian) ----

enum : uint8_t {
  REQ_GET_STATUS = 0x00,
  REQ_GET_DESCRIPTOR = 0x01,
  REQ_GET_FORMATS = 0x40,
  REQ_GET_PROPERTIES = 0x41,
  REQ_GET_CONNECTORS = 0x50,
  REQ_GET_CONNECTOR_PROPERTIES = 0x51,
  REQ_SET_CONNECTOR_FORCE_DETECT = 0x53,
  REQ_GET_CONNECTOR_STATUS = 0x54,
  REQ_GET_CONNECTOR_MODES = 0x55,
  REQ_GET_CONNECTOR_EDID = 0x56,
  REQ_SET_BUFFER = 0x60,
  REQ_SET_STATE_CHECK = 0x61,
  REQ_SET_STATE_COMMIT = 0x62,
  REQ_SET_CONTROLLER_ENABLE = 0x63,
  REQ_SET_DISPLAY_ENABLE = 0x64,
};

enum : uint8_t {
  STATUS_OK = 0x00,
  STATUS_NOT_SUPPORTED = 0x02,
  STATUS_PROTOCOL_ERROR = 0x03,
  STATUS_INVALID_PARAMETER = 0x04,
};

constexpr uint8_t FORMAT_R1 = 0x01;  // 1 bit per pixel, most significant bit on the left

struct __attribute__((packed)) DisplayDescriptor {
  uint32_t magic;
  uint8_t version;
  uint32_t flags;
  uint8_t compression;
  uint32_t maxBufferSize, minWidth, maxWidth, minHeight, maxHeight;
};
static_assert(sizeof(DisplayDescriptor) == 30);

struct __attribute__((packed)) DisplayMode {
  uint32_t clock;  // kHz
  uint16_t hdisplay, hsyncStart, hsyncEnd, htotal;
  uint16_t vdisplay, vsyncStart, vsyncEnd, vtotal;
  uint32_t flags;
};
static_assert(sizeof(DisplayMode) == 24);

struct __attribute__((packed)) ConnectorDescriptor {
  uint8_t type;
  uint32_t flags;
};
static_assert(sizeof(ConnectorDescriptor) == 5);

struct __attribute__((packed)) SetBuffer {
  uint32_t x, y, width, height, length;
  uint8_t compression;
  uint32_t compressedLength;
};
static_assert(sizeof(SetBuffer) == 25);

struct __attribute__((packed)) DisplayState {
  DisplayMode mode;
  uint8_t format;
  uint8_t connector;
};
static_assert(sizeof(DisplayState) == 26);

const DisplayDescriptor DESCRIPTOR = {
  0x1d50614d, 1, 0, 0, 0, gud::WIDTH, gud::WIDTH, gud::HEIGHT, gud::HEIGHT
};
const uint8_t FORMATS[] = { FORMAT_R1 };
// Flag 1: the host polls the connection status (Linux: every 10 s)
const ConnectorDescriptor CONNECTOR = { 0 /* Panel */, 1 };

// 80 x 50 total pixels * 30 Hz = 120 kHz, flag: preferred mode
const DisplayMode MODE = {
  120, gud::WIDTH, 74, 76, 80, gud::HEIGHT, 42, 44, 50, 1u << 10
};

// ---- State ----

constexpr uint16_t EP_SIZE = 64;

uint8_t interfaceDesc[9 + 7];
uint8_t interfaceNumber = 0xff;
uint8_t epOut = 0;

CFG_TUSB_MEM_ALIGN uint8_t ctrlBuf[64];
CFG_TUSB_MEM_ALIGN uint8_t packet[EP_SIZE];

uint8_t lastStatus = STATUS_OK;
SetBuffer rect;             // target of the current transfer
uint8_t rx[gud::FB_SIZE];   // image data from the host
uint32_t rxPos = 0;
bool receiving = false;

uint8_t frame[gud::FB_SIZE];  // complete frame in SSD1306 format
volatile bool frameDirty = false;
volatile bool controllerOn = false;
volatile bool displayOn = false;

volatile bool plugged = true;        // status polled by the host
volatile bool unplugSeen = false;    // host has read "disconnected"
volatile uint32_t unplugSeenAt = 0;

// After the host has configured the USB device, report "disconnected" for this long. The desktop can then
// add the USB device first and gets a separate hotplug event for the monitor. Mutter (GNOME) before version 52
// does not list the monitor otherwise (GNOME/mutter#4617), 2 seconds were too short when GNOME was busy.
constexpr uint32_t SETTLE_MS = 5000;
volatile uint32_t configuredAt = 0;
volatile bool polled = false;        // host has queried the status since the last reset

// Waiting for the host to switch the display on, see gud::connecting()
constexpr uint32_t CONNECT_TIMEOUT_MS = 30000;
volatile bool waiting = false;
volatile uint32_t waitingSince = 0;

void startWaiting() {
  waitingSince = millis();
  waiting = true;
}

void resetState() {
  receiving = false;
  rxPos = 0;
  controllerOn = false;
  displayOn = false;
  unplugSeen = false;
  polled = false;
  waiting = false;
  lastStatus = STATUS_OK;
}

// Rearrange row-based R1 data into SSD1306 pages
void blit() {
  const uint32_t pitch = (rect.width + 7) / 8;
  for (uint32_t row = 0; row < rect.height; row++) {
    for (uint32_t col = 0; col < rect.width; col++) {
      const bool on = rx[row * pitch + col / 8] & (0x80 >> (col % 8));
      const uint32_t x = rect.x + col, y = rect.y + row;
      uint8_t& dst = frame[(y / 8) * gud::WIDTH + x];
      const uint8_t bit = 1 << (y % 8);
      if (on) dst |= bit;
      else dst &= ~bit;
    }
  }
  frameDirty = true;
}

uint8_t startBuffer(const SetBuffer& r) {
  receiving = false;
  if (r.compression) return STATUS_INVALID_PARAMETER;
  if (!r.width || !r.height || r.x >= gud::WIDTH || r.y >= gud::HEIGHT ||
      r.width > gud::WIDTH - r.x || r.height > gud::HEIGHT - r.y) {
    return STATUS_INVALID_PARAMETER;
  }
  if (r.length != (r.width + 7) / 8 * r.height) return STATUS_INVALID_PARAMETER;
  rect = r;
  rxPos = 0;
  receiving = true;
  return STATUS_OK;
}

uint8_t checkState(const DisplayState& s) {
  if (s.mode.hdisplay != gud::WIDTH || s.mode.vdisplay != gud::HEIGHT ||
      s.format != FORMAT_R1 || s.connector != 0) {
    return STATUS_INVALID_PARAMETER;
  }
  return STATUS_OK;
}

// ---- Control requests ----

uint8_t connectorStatus() {
  if (!polled) {
    polled = true;
    startWaiting();
  }
  if (!plugged && !unplugSeen) {
    unplugSeenAt = millis();
    unplugSeen = true;
  }
  return plugged && millis() - configuredAt >= SETTLE_MS ? 1 : 0;
}

bool reply(uint8_t rhport, tusb_control_request_t const* req, const void* data, uint16_t len) {
  if (req->bRequest != REQ_GET_STATUS) lastStatus = STATUS_OK;
  memcpy(ctrlBuf, data, len);
  return tud_control_xfer(rhport, req, ctrlBuf, len);
}

// false causes a STALL, the host then queries GET_STATUS
bool fail(uint8_t status) {
  lastStatus = status;
  return false;
}

bool handleGet(uint8_t rhport, tusb_control_request_t const* req) {
  switch (req->bRequest) {
    case REQ_GET_STATUS: return reply(rhport, req, &lastStatus, 1);
    case REQ_GET_DESCRIPTOR: return reply(rhport, req, &DESCRIPTOR, sizeof(DESCRIPTOR));
    case REQ_GET_FORMATS: return reply(rhport, req, FORMATS, sizeof(FORMATS));
    case REQ_GET_CONNECTORS: return reply(rhport, req, &CONNECTOR, sizeof(CONNECTOR));
    case REQ_GET_CONNECTOR_STATUS: {
      const uint8_t status = connectorStatus();
      return reply(rhport, req, &status, 1);
    }
    case REQ_GET_CONNECTOR_MODES: return reply(rhport, req, &MODE, sizeof(MODE));
    // No properties and no EDID: empty reply
    case REQ_GET_PROPERTIES:
    case REQ_GET_CONNECTOR_PROPERTIES:
    case REQ_GET_CONNECTOR_EDID: return reply(rhport, req, ctrlBuf, 0);
  }
  return fail(STATUS_NOT_SUPPORTED);
}

// Expected data length of a SET request, -1 = unknown
int setLength(uint8_t request) {
  switch (request) {
    case REQ_SET_CONNECTOR_FORCE_DETECT:
    case REQ_SET_STATE_COMMIT: return 0;
    case REQ_SET_CONTROLLER_ENABLE:
    case REQ_SET_DISPLAY_ENABLE: return 1;
    case REQ_SET_BUFFER: return sizeof(SetBuffer);
    case REQ_SET_STATE_CHECK: return sizeof(DisplayState);
  }
  return -1;
}

bool handleSetSetup(uint8_t rhport, tusb_control_request_t const* req) {
  const int len = setLength(req->bRequest);
  if (len < 0) return fail(STATUS_NOT_SUPPORTED);
  if (req->wLength != len) return fail(STATUS_PROTOCOL_ERROR);
  lastStatus = STATUS_OK;
  if (len == 0) return tud_control_status(rhport, req);
  return tud_control_xfer(rhport, req, ctrlBuf, len);
}

bool handleSetData(tusb_control_request_t const* req) {
  switch (req->bRequest) {
    case REQ_SET_BUFFER: {
      SetBuffer r;
      memcpy(&r, ctrlBuf, sizeof(r));
      lastStatus = startBuffer(r);
      break;
    }
    case REQ_SET_STATE_CHECK: {
      DisplayState s;
      memcpy(&s, ctrlBuf, sizeof(s));
      lastStatus = checkState(s);
      break;
    }
    case REQ_SET_CONTROLLER_ENABLE: controllerOn = ctrlBuf[0]; break;
    case REQ_SET_DISPLAY_ENABLE: displayOn = ctrlBuf[0]; break;
  }
  if (controllerOn && displayOn) waiting = false;
  return lastStatus == STATUS_OK;
}

// ---- TinyUSB class driver ----

void drvInit() {}
bool drvDeinit() { return true; }

void drvReset(uint8_t) {
  resetState();
  interfaceNumber = 0xff;
}

uint16_t drvOpen(uint8_t rhport, tusb_desc_interface_t const* itf, uint16_t maxLen) {
  if (itf->bInterfaceClass != TUSB_CLASS_VENDOR_SPECIFIC || itf->bNumEndpoints != 1 ||
      maxLen < sizeof(interfaceDesc)) {
    return 0;
  }
  auto ep = reinterpret_cast<tusb_desc_endpoint_t const*>(tu_desc_next(itf));
  if (!usbd_edpt_open(rhport, ep)) return 0;
  interfaceNumber = itf->bInterfaceNumber;
  configuredAt = millis();
  // Always request a single packet: this way a frame also ends cleanly if its
  // length is a multiple of 64 (the host does not send a zero-length packet).
  usbd_edpt_xfer(rhport, epOut, packet, EP_SIZE);
  return sizeof(interfaceDesc);
}

bool drvControl(uint8_t, uint8_t, tusb_control_request_t const*) {
  return false;  // vendor requests arrive via tud_vendor_control_xfer_cb
}

bool drvXfer(uint8_t rhport, uint8_t ep, xfer_result_t result, uint32_t len) {
  if (ep != epOut) return false;
  if (result == XFER_RESULT_SUCCESS && receiving) {
    len = min(len, rect.length - rxPos);
    memcpy(rx + rxPos, packet, len);
    rxPos += len;
    if (rxPos == rect.length) {
      receiving = false;
      blit();
    }
  }
  return usbd_edpt_xfer(rhport, epOut, packet, EP_SIZE);
}

usbd_class_driver_t makeDriver() {
  usbd_class_driver_t d = {};
  d.name = "GUD";
  d.init = drvInit;
  d.deinit = drvDeinit;
  d.reset = drvReset;
  d.open = drvOpen;
  d.control_xfer_cb = drvControl;
  d.xfer_cb = drvXfer;
  return d;
}

}  // namespace

// Both functions are called by TinyUSB
extern "C" usbd_class_driver_t const* usbd_app_driver_get_cb(uint8_t* count) {
  static const usbd_class_driver_t driver = makeDriver();
  *count = 1;
  return &driver;
}

extern "C" bool tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage,
                                           tusb_control_request_t const* req) {
  if (req->bmRequestType_bit.recipient != TUSB_REQ_RCPT_INTERFACE ||
      tu_u16_low(req->wIndex) != interfaceNumber) {
    return false;
  }
  const bool in = req->bmRequestType_bit.direction == TUSB_DIR_IN;
  if (stage == CONTROL_STAGE_SETUP) {
    return in ? handleGet(rhport, req) : handleSetSetup(rhport, req);
  }
  if (stage == CONTROL_STAGE_DATA && !in) return handleSetData(req);
  return true;
}

namespace gud {

void begin(const char* productName) {
  USB.disconnect();
  epOut = USB.registerEndpointOut();
  const uint8_t desc[] = {
    9, TUSB_DESC_INTERFACE, 0 /* set by the core */, 0, 1, TUSB_CLASS_VENDOR_SPECIFIC, 0, 0, 0,
    7, TUSB_DESC_ENDPOINT, epOut, TUSB_XFER_BULK, U16_TO_U8S_LE(EP_SIZE), 0
  };
  static_assert(sizeof(desc) == sizeof(interfaceDesc));
  memcpy(interfaceDesc, desc, sizeof(desc));
  USB.registerInterface(1, USBClass::simpleInterface, interfaceDesc, sizeof(interfaceDesc), 20, 0);
  USB.setVIDPID(0x1d50, 0x614d);  // ID reserved for GUD displays
  USB.setManufacturer("TinyCircuits");
  USB.setProduct(productName);
  USB.connect();
}

bool active() {
  return tud_ready() && controllerOn && displayOn;
}

void setPlugged(bool on) {
  unplugSeen = false;
  plugged = on;
  if (on && polled) startWaiting();
}

bool isPlugged() {
  return plugged;
}

bool connecting() {
  return tud_ready() && waiting && millis() - waitingSince < CONNECT_TIMEOUT_MS;
}

bool released() {
  if (!tud_ready()) return true;
  // Wait briefly: the desktop only reacts after the status poll
  return unplugSeen && !active() && millis() - unplugSeenAt > 2000;
}

bool takeFrame(uint8_t* dst, bool force) {
  if (!frameDirty && !force) return false;
  frameDirty = false;  // before copying: a new frame sets it again
  memcpy(dst, frame, FB_SIZE);
  return true;
}

}  // namespace gud
