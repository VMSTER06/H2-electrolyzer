#ifndef H2_LED_H
#define H2_LED_H
// =====================================================================================
//  ⚡ v6.8: АДРЕСНАЯ ПОДСВЕТКА КОРПУСА МОЗГА (16 × WS2812B на свободном GPIO 3 / RX0)
// -------------------------------------------------------------------------------------
//  • Ноль внешних библиотек: аппаратный RMT встроен в ESP32 Arduino Core 3.x (и 2.x).
//  • GPIO 3 (RX0) свободен: Serial.read() в прошивке не используется, TX0 продолжает
//    печатать логи; резистор 330–470 Ом на DIN не мешает прошивке по USB.
//  • 8 эффектов (0=Авто/Сценарии, 1=Давление, 2=Радуга, 3=Дыхание, 4=Огонь, 5=Комета,
//    6=Статика, 7=Свой конструктор) + 5 сценариев (Ожидание, Работа, Репульсор,
//    Продувка, Авария). Настройки сохраняются в NVS ("h2led").
//  • HTTP API: GET /led/cfg, GET /led/set?...
//  • Радиокоманды пульта: CMD_LED_TOGGLE (13), CMD_LED_EF_BASE..+7 (20..27).
// =====================================================================================
#include <Arduino.h>
#include <Preferences.h>
#include <ESPAsyncWebServer.h>
#include "h2_protocol.h"

#define PIN_LED_STRIP    3     // Свободный выходной пин RX0 (через резистор 330–470 Ом → DIN)
#define LED_STRIP_COUNT  16    // 16 адресных светодиодов WS2812B (лента 30 LED/м)

// Внешние переменные состояния мозга из H2_Brain_v5.ino
extern AsyncWebServer server;
extern volatile bool wsStateChanged;
extern float currentPressure, targetPressure;
extern bool  systemOn, isLocked, isPurging, isPurgeShort, repulsorActive;
extern bool  manualGasActive, electroOn, overpressureLock, tiltLock;
extern bool  overheatLock, leakLock, pressureFault, mpuFault;
extern unsigned long repulsorStart;
extern const unsigned long T_REPULSOR_TOTAL, T_REPULSOR_PIEZO_AT;

// ── Состояние и настройки подсветки (сохраняются в NVS "h2led") ──────────────
volatile bool     ledEnabled = true;      // вкл/выкл
volatile uint8_t  ledEffect  = 0;         // 0=Авто, 1=Давл, 2=Радуга, 3=Дых, 4=Огонь, 5=Комета, 6=Статика, 7=Свой
volatile uint8_t  ledBright  = 45;        // яркость 5..100 % (45% ≈ 0.35 А макс для 16 шт.)
volatile uint8_t  ledSpeed   = 50;        // скорость анимации 1..100
volatile uint32_t ledColor1  = 0x00D4FF;  // основной цвет RRGGBB (бирюзовый)
volatile uint32_t ledColor2  = 0x00FF66;  // второй цвет RRGGBB (зелёный)
volatile uint8_t  ledStyle   = 2;         // стиль эффекта 7: 0=Статика, 1=Дыхание, 2=Градиент, 3=Комета, 4=Строб, 5=Искры

// Сценарии использования (для режима 0=Авто):
//   0..7 = конкретный эффект, 8 = выключено, 9 = встроенное авто-поведение события
volatile uint8_t  ledScIdle  = 9;         // Ожидание (OFF / LOCK)
volatile uint8_t  ledScRun   = 9;         // Работа (ON)
volatile uint8_t  ledScRep   = 9;         // Репульсор (800 мс)
volatile uint8_t  ledScPurge = 9;         // Продувка
volatile uint8_t  ledScAlarm = 9;         // Авария (приоритет поверх всех эффектов, если != 8)

static bool          ledHwOk    = false;
static uint8_t       ledBuf[LED_STRIP_COUNT][3];   // [i][0]=R, [1]=G, [2]=B
static rmt_data_t    ledRmt[LED_STRIP_COUNT * 24];
static unsigned long ledLastMs  = 0;
#if ESP_ARDUINO_VERSION_MAJOR < 3
static rmt_obj_t*    ledRmtObj  = nullptr;
#endif

// ── Вспомогательные функции цвета ────────────────────────────────────────────
static inline void ledClear() {
  memset(ledBuf, 0, sizeof(ledBuf));
}

static inline void ledSetPx(int i, uint8_t r, uint8_t g, uint8_t b) {
  if (i < 0 || i >= LED_STRIP_COUNT) return;
  ledBuf[i][0] = r;
  ledBuf[i][1] = g;
  ledBuf[i][2] = b;
}

static inline void ledSetPxHex(int i, uint32_t c, uint8_t scale = 255) {
  uint8_t r = ((c >> 16) & 0xFF) * scale / 255;
  uint8_t g = ((c >>  8) & 0xFF) * scale / 255;
  uint8_t b = ( c        & 0xFF) * scale / 255;
  ledSetPx(i, r, g, b);
}

static void ledHsv(uint8_t h, uint8_t s, uint8_t v, uint8_t &r, uint8_t &g, uint8_t &b) {
  if (s == 0) { r = g = b = v; return; }
  uint8_t reg = h / 43;
  uint8_t rem = (h - (reg * 43)) * 6;
  uint8_t p = (v * (255 - s)) >> 8;
  uint8_t q = (v * (255 - ((s * rem) >> 8))) >> 8;
  uint8_t t = (v * (255 - ((s * (255 - rem)) >> 8))) >> 8;
  switch (reg) {
    case 0:  r = v; g = t; b = p; break;
    case 1:  r = q; g = v; b = p; break;
    case 2:  r = p; g = v; b = t; break;
    case 3:  r = p; g = q; b = v; break;
    case 4:  r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
  }
}

static uint32_t ledBlend(uint32_t c1, uint32_t c2, uint8_t t) {
  uint8_t r1 = (c1 >> 16) & 0xFF, g1 = (c1 >> 8) & 0xFF, b1 = c1 & 0xFF;
  uint8_t r2 = (c2 >> 16) & 0xFF, g2 = (c2 >> 8) & 0xFF, b2 = c2 & 0xFF;
  uint8_t r = r1 + ((int)(r2 - r1) * t) / 255;
  uint8_t g = g1 + ((int)(g2 - g1) * t) / 255;
  uint8_t b = b1 + ((int)(b2 - b1) * t) / 255;
  return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

static uint8_t ledSin8(uint8_t x) {
  // Плавная синусоида 0..255
  float rad = (float)x * (2.0f * 3.1415926f / 256.0f);
  return (uint8_t)(127.5f + 127.5f * sinf(rad));
}

// ── Отправка кадра в WS2812B по RMT (порядок GRB, 1 тик = 0.1 мкс) ──────────
static void ledShow() {
  if (!ledHwOk) return;
  uint8_t br = ledBright;
  if (br > 100) br = 100;
  // Ограничение яркости (100% → 255)
  uint16_t scale = (uint16_t)br * 255 / 100;

  size_t idx = 0;
  for (int i = 0; i < LED_STRIP_COUNT; i++) {
    // WS2812B принимает байты в порядке G, R, B
    uint8_t grb[3] = {
      (uint8_t)((ledBuf[i][1] * scale) >> 8),
      (uint8_t)((ledBuf[i][0] * scale) >> 8),
      (uint8_t)((ledBuf[i][2] * scale) >> 8)
    };
    for (int col = 0; col < 3; col++) {
      uint8_t byte = grb[col];
      for (int bit = 7; bit >= 0; bit--) {
        if (byte & (1 << bit)) {
          // Бит '1': 0.8 мкс HIGH, 0.4 мкс LOW
          ledRmt[idx].level0 = 1; ledRmt[idx].duration0 = 8;
          ledRmt[idx].level1 = 0; ledRmt[idx].duration1 = 4;
        } else {
          // Бит '0': 0.4 мкс HIGH, 0.8 мкс LOW
          ledRmt[idx].level0 = 1; ledRmt[idx].duration0 = 4;
          ledRmt[idx].level1 = 0; ledRmt[idx].duration1 = 8;
        }
        idx++;
      }
    }
  }
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  rmtWrite(PIN_LED_STRIP, ledRmt, idx, 50);
#else
  if (ledRmtObj) rmtWrite(ledRmtObj, ledRmt, idx);
#endif
}

// ── NVS: загрузка и сохранение (свой Preferences — безопасно с ядра 0 и 1) ──
void ledSaveCfg() {
  Preferences p;
  p.begin("h2led", false);
  p.putBool ("on",  ledEnabled);
  p.putUChar("ef",  ledEffect);
  p.putUChar("br",  ledBright);
  p.putUChar("spd", ledSpeed);
  p.putUInt ("c1",  ledColor1);
  p.putUInt ("c2",  ledColor2);
  p.putUChar("st",  ledStyle);
  p.putUChar("si",  ledScIdle);
  p.putUChar("sr",  ledScRun);
  p.putUChar("sp",  ledScRep);
  p.putUChar("su",  ledScPurge);
  p.putUChar("sa",  ledScAlarm);
  p.end();
}

void ledLoadCfg() {
  Preferences p;
  p.begin("h2led", true);
  ledEnabled = p.getBool ("on",  true);
  ledEffect  = p.getUChar("ef",  0);
  ledBright  = p.getUChar("br",  45);
  ledSpeed   = p.getUChar("spd", 50);
  ledColor1  = p.getUInt ("c1",  0x00D4FF) & 0xFFFFFF;
  ledColor2  = p.getUInt ("c2",  0x00FF66) & 0xFFFFFF;
  ledStyle   = p.getUChar("st",  2);
  ledScIdle  = p.getUChar("si",  9);
  ledScRun   = p.getUChar("sr",  9);
  ledScRep   = p.getUChar("sp",  9);
  ledScPurge = p.getUChar("su",  9);
  ledScAlarm = p.getUChar("sa",  9);
  p.end();
  if (ledEffect >= LED_EF_COUNT) ledEffect = 0;
  if (ledBright < 5)   ledBright = 5;
  if (ledBright > 100) ledBright = 100;
  if (ledSpeed  < 1)   ledSpeed  = 1;
  if (ledSpeed  > 100) ledSpeed  = 100;
  if (ledStyle  > 5)   ledStyle  = 0;
}

void ledInit() {
  ledLoadCfg();
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledHwOk = rmtInit(PIN_LED_STRIP, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, 10000000);
#else
  ledRmtObj = rmtInit(PIN_LED_STRIP, true, RMT_MEM_64);
  if (ledRmtObj) { rmtSetTick(ledRmtObj, 100.0f); ledHwOk = true; }
#endif
  ledClear();
  ledShow();
  Serial.printf("[LED] WS2812B x%d на GPIO%d: %s (вкл=%d, эф=%u, ярк=%u%%)\n",
    LED_STRIP_COUNT, PIN_LED_STRIP, ledHwOk ? "OK" : "FAIL",
    ledEnabled ? 1 : 0, (unsigned)ledEffect, (unsigned)ledBright);
}

// ── Команды управления (с пульта / веба) ────────────────────────────────────
void ledToggle() {
  ledEnabled = !ledEnabled;
  ledSaveCfg();
  wsStateChanged = true;
  Serial.printf("[LED] %s\n", ledEnabled ? "ВКЛ" : "ВЫКЛ");
}

void ledSelectEffect(uint8_t idx) {
  if (idx >= LED_EF_COUNT) return;
  ledEffect  = idx;
  ledEnabled = true;   // выбор эффекта в меню пульта сразу включает подсветку
  ledSaveCfg();
  wsStateChanged = true;
  Serial.printf("[LED] эффект=%u\n", (unsigned)idx);
}

// ── Рендер отдельных эффектов ───────────────────────────────────────────────
static void renderPressureBar(unsigned long now, float maxBar, bool wave) {
  float frac = (maxBar > 0.1f) ? (currentPressure / maxBar) : 0.0f;
  if (frac < 0.0f) frac = 0.0f;
  if (frac > 1.0f) frac = 1.0f;
  float lit = frac * LED_STRIP_COUNT;
  int full = (int)lit;
  uint8_t part = (uint8_t)((lit - full) * 255.0f);

  uint8_t phase = (uint8_t)((now * (10 + ledSpeed)) / 400);
  for (int i = 0; i < LED_STRIP_COUNT; i++) {
    uint8_t t = (uint8_t)(i * 255 / (LED_STRIP_COUNT - 1));
    // Цвет от синего (низкое) → бирюза → зелёный → янтарь у верха
    uint32_t c = (i < LED_STRIP_COUNT * 3 / 4)
      ? ledBlend(0x0066FF, 0x00FF66, (uint8_t)(i * 255 / (LED_STRIP_COUNT * 3 / 4)))
      : ledBlend(0x00FF66, 0xFF9900, (uint8_t)((i - LED_STRIP_COUNT * 3 / 4) * 255 / (LED_STRIP_COUNT / 4)));
    uint8_t k = 0;
    if (i < full) k = 255;
    else if (i == full) k = part;
    if (wave && k > 40) {
      uint8_t w = ledSin8((uint8_t)(phase - i * 24));
      k = (uint8_t)((uint16_t)k * (160 + (w * 95 / 255)) / 255);
    }
    if (k == 0 && i == 0) ledSetPxHex(0, 0x003355, 70);   // слабая база, чтобы видно было «живой»
    else ledSetPxHex(i, c, k);
  }
}

static void renderEffectById(uint8_t ef, unsigned long now) {
  uint32_t sp = 10 + (uint32_t)ledSpeed * 2;
  switch (ef) {
    case 1: // Шкала давления 0..6.5 бар
      renderPressureBar(now, MAX_TARGET_PRESSURE, electroOn);
      break;

    case 2: { // Радуга
      uint8_t base = (uint8_t)((now * sp) / 600);
      for (int i = 0; i < LED_STRIP_COUNT; i++) {
        uint8_t r, g, b;
        ledHsv((uint8_t)(base + i * (256 / LED_STRIP_COUNT)), 255, 255, r, g, b);
        ledSetPx(i, r, g, b);
      }
      break;
    }

    case 3: { // Дыхание (ledColor1)
      uint8_t v = 25 + (uint8_t)((uint16_t)ledSin8((uint8_t)((now * sp) / 700)) * 230 / 255);
      for (int i = 0; i < LED_STRIP_COUNT; i++) ledSetPxHex(i, ledColor1, v);
      break;
    }

    case 4: { // Огонь / Плазма
      for (int i = 0; i < LED_STRIP_COUNT; i++) {
        uint8_t n = ledSin8((uint8_t)((now * sp) / 220 + i * 53)) ^
                    ledSin8((uint8_t)((now * sp) / 370 + i * 97));
        uint8_t v = 90 + (n % 165);
        uint32_t c = ledBlend(0xFF1A00, 0xFFAA00, n);
        ledSetPxHex(i, c, v);
      }
      break;
    }

    case 5: { // Комета
      uint8_t pos = (uint8_t)(((now * sp) / 1400) % LED_STRIP_COUNT);
      for (int i = 0; i < LED_STRIP_COUNT; i++) {
        int dist = (pos - i + LED_STRIP_COUNT) % LED_STRIP_COUNT;
        uint8_t v = (dist == 0) ? 255 : (dist < 6 ? (uint8_t)(220 >> dist) : 0);
        uint32_t c = ledBlend(ledColor1, ledColor2, (uint8_t)(dist * 40));
        ledSetPxHex(i, c, v);
      }
      break;
    }

    case 6: // Статика (ledColor1)
      for (int i = 0; i < LED_STRIP_COUNT; i++) ledSetPxHex(i, ledColor1, 255);
      break;

    case 7: { // Свой (конструктор из приложения)
      uint8_t st = ledStyle;
      if (st == 0) { // Статика (градиент C1→C2)
        for (int i = 0; i < LED_STRIP_COUNT; i++) {
          uint8_t t = (uint8_t)(i * 255 / (LED_STRIP_COUNT - 1));
          ledSetPxHex(i, ledBlend(ledColor1, ledColor2, t), 255);
        }
      } else if (st == 1) { // Дыхание C1 ↔ C2
        uint8_t w = ledSin8((uint8_t)((now * sp) / 700));
        uint32_t c = ledBlend(ledColor1, ledColor2, w);
        uint8_t v = 30 + (uint8_t)((uint16_t)w * 225 / 255);
        for (int i = 0; i < LED_STRIP_COUNT; i++) ledSetPxHex(i, c, v);
      } else if (st == 2) { // Бегущая волна C1 ↔ C2
        uint8_t ph = (uint8_t)((now * sp) / 450);
        for (int i = 0; i < LED_STRIP_COUNT; i++) {
          uint8_t w = ledSin8((uint8_t)(ph + i * 16));
          ledSetPxHex(i, ledBlend(ledColor1, ledColor2, w), 255);
        }
      } else if (st == 3) { // Двойная комета C1 / C2
        uint8_t p1 = (uint8_t)(((now * sp) / 1400) % LED_STRIP_COUNT);
        uint8_t p2 = (uint8_t)((p1 + LED_STRIP_COUNT / 2) % LED_STRIP_COUNT);
        for (int i = 0; i < LED_STRIP_COUNT; i++) {
          int d1 = (p1 - i + LED_STRIP_COUNT) % LED_STRIP_COUNT;
          int d2 = (p2 - i + LED_STRIP_COUNT) % LED_STRIP_COUNT;
          if (d1 < 5)      ledSetPxHex(i, ledColor1, (uint8_t)(255 >> d1));
          else if (d2 < 5) ledSetPxHex(i, ledColor2, (uint8_t)(255 >> d2));
          else             ledSetPx(i, 0, 0, 0);
        }
      } else if (st == 4) { // Строб / маяк C1 ↔ C2
        bool half = ((now * sp) / 3500) & 1;
        uint32_t c = half ? ledColor1 : ledColor2;
        bool on = (((now * sp) / 1750) & 1) == 0;
        for (int i = 0; i < LED_STRIP_COUNT; i++) ledSetPxHex(i, c, on ? 255 : 20);
      } else { // 5 = Искры на фоне C2 вспышки C1
        for (int i = 0; i < LED_STRIP_COUNT; i++) {
          uint8_t h = (uint8_t)((now / 60 + i * 37) * 131);
          if (h > 230) ledSetPxHex(i, ledColor1, 255);
          else         ledSetPxHex(i, ledColor2, 45);
        }
      }
      break;
    }

    default:
      ledClear();
      break;
  }
}

// ── Основной тик подсветки (вызывать в loop до ранних return, ~33 Гц) ────────
void ledTick(unsigned long now) {
  if (!ledHwOk) return;
  if (now - ledLastMs < 30) return;
  ledLastMs = now;

  if (!ledEnabled) {
    ledClear();
    ledShow();
    return;
  }

  bool alarm = overpressureLock || tiltLock || overheatLock || leakLock || pressureFault || mpuFault;

  // Приоритет аварии поверх любого эффекта (если сценарий аварии не отключён = 8)
  if (alarm && ledScAlarm != 8) {
    if (ledScAlarm == 9 || ledScAlarm == 0) {
      // Встроенная аварийная красная пульсация
      bool flash = ((now / 180) & 1) == 0;
      for (int i = 0; i < LED_STRIP_COUNT; i++) {
        ledSetPx(i, flash ? 255 : 35, 0, 0);
      }
    } else {
      renderEffectById(ledScAlarm, now);
    }
    ledShow();
    return;
  }

  // Ручной выбор эффекта (1..7)
  if (ledEffect >= 1 && ledEffect < LED_EF_COUNT) {
    renderEffectById(ledEffect, now);
    ledShow();
    return;
  }

  // Режим 0 = Авто (по сценариям событий установки)
  if (repulsorActive) {
    uint8_t sc = ledScRep;
    if (sc == 8) { ledClear(); }
    else if (sc >= 1 && sc < LED_EF_COUNT) { renderEffectById(sc, now); }
    else {
      // Встроенный эффект репульсора: 700 мс разгон → 100 мс белая вспышка искры
      long dt = (long)(now - repulsorStart);
      if (dt >= (long)T_REPULSOR_PIEZO_AT) {
        for (int i = 0; i < LED_STRIP_COUNT; i++) ledSetPx(i, 255, 255, 255);
      } else {
        int lit = (dt > 0) ? (int)(dt * LED_STRIP_COUNT / (long)T_REPULSOR_PIEZO_AT) : 0;
        for (int i = 0; i < LED_STRIP_COUNT; i++) {
          if (i <= lit) ledSetPxHex(i, ledBlend(0x00A0FF, 0xFFFFFF, (uint8_t)(i * 255 / LED_STRIP_COUNT)), 255);
          else          ledSetPx(i, 0, 0, 0);
        }
      }
    }
  } else if (isPurging || isPurgeShort) {
    uint8_t sc = ledScPurge;
    if (sc == 8) { ledClear(); }
    else if (sc >= 1 && sc < LED_EF_COUNT) { renderEffectById(sc, now); }
    else {
      // Встроенная продувка: янтарная шкала стекает к нулю
      float frac = constrain(currentPressure / MAX_TARGET_PRESSURE, 0.0f, 1.0f);
      int lit = max(1, (int)(frac * LED_STRIP_COUNT));
      uint8_t ph = (uint8_t)(now / 12);
      for (int i = 0; i < LED_STRIP_COUNT; i++) {
        if (i < lit) {
          uint8_t w = 130 + (ledSin8((uint8_t)(ph + i * 28)) >> 1);
          ledSetPxHex(i, 0xFF8800, w);
        } else ledSetPx(i, 0, 0, 0);
      }
    }
  } else if (systemOn && !isLocked) {
    uint8_t sc = ledScRun;
    if (sc == 8) { ledClear(); }
    else if (sc >= 1 && sc < LED_EF_COUNT) { renderEffectById(sc, now); }
    else {
      // Встроенная работа: шкала давления до цели + волна при активном MOSFET
      renderPressureBar(now, targetPressure > 0.5f ? targetPressure : MAX_TARGET_PRESSURE, electroOn || manualGasActive);
    }
  } else {
    uint8_t sc = ledScIdle;
    if (sc == 8) { ledClear(); }
    else if (sc >= 1 && sc < LED_EF_COUNT) { renderEffectById(sc, now); }
    else {
      // Встроенное ожидание: мягкое бирюзовое дыхание (не слепит)
      uint8_t v = 18 + (uint8_t)((uint16_t)ledSin8((uint8_t)(now / 16)) * 85 / 255);
      for (int i = 0; i < LED_STRIP_COUNT; i++) ledSetPxHex(i, 0x00A8CC, v);
    }
  }

  ledShow();
}

// ── HTTP API (/led/cfg, /led/set) ───────────────────────────────────────────
static void ledBuildJson(char* buf, size_t len) {
  snprintf(buf, len,
    "{\"on\":%d,\"ef\":%u,\"br\":%u,\"spd\":%u,\"c1\":\"%06lx\",\"c2\":\"%06lx\",\"st\":%u,"
    "\"si\":%u,\"sr\":%u,\"sp\":%u,\"su\":%u,\"sa\":%u}",
    ledEnabled ? 1 : 0, (unsigned)ledEffect, (unsigned)ledBright, (unsigned)ledSpeed,
    (unsigned long)(ledColor1 & 0xFFFFFF), (unsigned long)(ledColor2 & 0xFFFFFF),
    (unsigned)ledStyle,
    (unsigned)ledScIdle, (unsigned)ledScRun, (unsigned)ledScRep,
    (unsigned)ledScPurge, (unsigned)ledScAlarm);
}

static bool ledParseHexColor(const String& s, uint32_t &out) {
  if (s.length() != 6) return false;
  uint32_t v = 0;
  for (int i = 0; i < 6; i++) {
    char c = s[i];
    uint8_t d;
    if (c >= '0' && c <= '9')      d = c - '0';
    else if (c >= 'a' && c <= 'f') d = 10 + (c - 'a');
    else if (c >= 'A' && c <= 'F') d = 10 + (c - 'A');
    else return false;
    v = (v << 4) | d;
  }
  out = v;
  return true;
}

void ledRegisterHttp() {
  server.on("/led/cfg", HTTP_GET, [](AsyncWebServerRequest* req) {
    char buf[220];
    ledBuildJson(buf, sizeof(buf));
    req->send(200, "application/json", buf);
  });

  server.on("/led/set", HTTP_GET, [](AsyncWebServerRequest* req) {
    bool changed = false;
    if (req->hasParam("on")) {
      int v = req->getParam("on")->value().toInt();
      if (v != 0 && v != 1) { req->send(400, "text/plain", "bad on"); return; }
      ledEnabled = (v == 1); changed = true;
    }
    if (req->hasParam("ef")) {
      int v = req->getParam("ef")->value().toInt();
      if (v < 0 || v >= LED_EF_COUNT) { req->send(400, "text/plain", "bad ef"); return; }
      ledEffect = (uint8_t)v; changed = true;
    }
    if (req->hasParam("br")) {
      int v = req->getParam("br")->value().toInt();
      if (v < 5 || v > 100) { req->send(400, "text/plain", "bad br"); return; }
      ledBright = (uint8_t)v; changed = true;
    }
    if (req->hasParam("spd")) {
      int v = req->getParam("spd")->value().toInt();
      if (v < 1 || v > 100) { req->send(400, "text/plain", "bad spd"); return; }
      ledSpeed = (uint8_t)v; changed = true;
    }
    if (req->hasParam("c1")) {
      uint32_t c;
      if (!ledParseHexColor(req->getParam("c1")->value(), c)) { req->send(400, "text/plain", "bad c1"); return; }
      ledColor1 = c; changed = true;
    }
    if (req->hasParam("c2")) {
      uint32_t c;
      if (!ledParseHexColor(req->getParam("c2")->value(), c)) { req->send(400, "text/plain", "bad c2"); return; }
      ledColor2 = c; changed = true;
    }
    if (req->hasParam("st")) {
      int v = req->getParam("st")->value().toInt();
      if (v < 0 || v > 5) { req->send(400, "text/plain", "bad st"); return; }
      ledStyle = (uint8_t)v; changed = true;
    }
    auto setSc = [&](const char* key, volatile uint8_t &dst) -> bool {
      if (!req->hasParam(key)) return true;
      int v = req->getParam(key)->value().toInt();
      if (v < 0 || v > 9) { req->send(400, "text/plain", "bad sc"); return false; }
      dst = (uint8_t)v; changed = true;
      return true;
    };
    if (!setSc("si", ledScIdle))  return;
    if (!setSc("sr", ledScRun))   return;
    if (!setSc("sp", ledScRep))   return;
    if (!setSc("su", ledScPurge)) return;
    if (!setSc("sa", ledScAlarm)) return;

    if (changed) {
      ledSaveCfg();
      wsStateChanged = true;
    }
    char buf[220];
    ledBuildJson(buf, sizeof(buf));
    req->send(200, "application/json", buf);
  });
}

#endif // H2_LED_H
