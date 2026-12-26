/*
 * =====================================================================================
 *  H2 Wi-Fi SCANNER / MONITOR  (ESP32 DevKit v1, плата пульта H2)  v2.1
 * =====================================================================================
 *
 *  Учебный проект по кибербезопасности. Пассивный анализатор Wi-Fi-эфира:
 *  устройство ТОЛЬКО СЛУШАЕТ радиоканал и НИЧЕГО не передаёт — не подключается
 *  к сетям, не шлёт пакеты (даже probe-запросы: скан точек идёт в ПАССИВНОМ режиме).
 *
 *  ЭКРАНЫ (переход по меню кнопками):
 *    ЭФИР          — загрузка каналов 1..13 (кадров/с), курсор по каналам,
 *                    подсказка «лучший канал» из 1/6/11 с учётом перекрытия.
 *    ТОЧКИ         — список точек доступа (сортировка: сигнал / имя / канал).
 *    КАРТОЧКА      — полное имя, MAC (BSSID), канал, RSSI, качество %, шифрование,
 *                    оценка безопасности, загрузка её канала.
 *    ПОИСК ТОЧКИ   — «счётчик Гейгера»: частый скан одного канала, крупный RSSI,
 *                    зуммер пищит тем чаще и выше, чем ближе точка.
 *    БЕЗОПАСНОСТЬ  — сводка: сколько открытых / WEP / WPA2 / WPA3 / скрытых сетей.
 *    СПРАВКА       — что делает каждая кнопка.
 *    ОБ УСТРОЙСТВЕ — версия, время работы, число циклов, свободная память.
 *
 *  КНОПКИ (все 8 кнопок пульта H2, два ряда по 4; замыкают пин на GND).
 *  Место — ряд и номер слева направо, как на корпусе (проверено на плате):
 *    Место     GPIO  коротко                  удержание 0,7 с
 *    Верх 1    16    пересканировать          автообновление вкл/выкл
 *    Верх 2    17    НАЗАД                    в главное меню
 *    Верх 3    25    экран ЭФИР               экран БЕЗОПАСНОСТЬ
 *    Верх 4    26    OK / выбрать             поиск точки под курсором
 *    Низ 1     34    звук вкл/выкл            справка по кнопкам
 *    Низ 2     33    ВВЕРХ / влево (автоповтор)
 *    Низ 3     32    ВНИЗ / вправо (автоповтор)
 *    Низ 4     27    экран ТОЧКИ              следующая сортировка
 *
 *  ЗВУК (пассивный зуммер пульта через NPN-ключ на GPIO2, ШИМ LEDC):
 *    щелчок на нажатие, двойной тон на удержание, «вверх/вниз» — вкл/выкл настроек,
 *    тревога при появлении НОВОЙ открытой сети, пульс в режиме поиска точки.
 *    Все звуки неблокирующие (секвенсор нот в loop()).
 *
 *  ЖЕЛЕЗО:  OLED SSD1306 128×64 I²C: SDA=21 SCL=22 адрес 0x3C.
 *  СВЕТОДИОДЫ (все 4 светодиода пульта, логика — в serviceLeds()):
 *    POWER  (GPIO13) — режим: горит = автообновление ВКЛ, мигает 1 Гц = ручной режим;
 *                      на каждое нажатие кнопки коротко гаснет (подтверждение).
 *    TX     (GPIO14) — приём: мерцает в такт кадрам (эфир), часто мигает (скан точек),
 *                      вспыхивает с каждым писком (поиск точки).
 *    STATUS (GPIO12) — безопасность: не горит = открытых/WEP сетей нет, горит = есть,
 *                      быстро мигает 4 с после появления НОВОЙ открытой сети.
 *    Синий LED платы (GPIO2) — стоит на одной линии с ключом зуммера, поэтому
 *                      светится вместе с каждым звуком (дублирует звук светом).
 *           Дисплей не обязателен — всё дублируется в Serial 115200.
 *  БИБЛИОТЕКИ: GyverOLED (через обёртку h2_oled.h — копия из H2_Remote_v5). Ядро esp32 3.x.
 *
 *  КАК УСТРОЕН ЦИКЛ ИЗМЕРЕНИЯ (всё неблокирующее — кнопки работают всегда):
 *    1) ЭФИР:  promiscuous-режим, встаём на каждый канал на DWELL_MS и считаем кадры
 *              (содержимое кадров не разбираем и не храним).
 *    2) ТОЧКИ: асинхронный ПАССИВНЫЙ WiFi.scanNetworks — приёмник собирает маяки (beacon).
 *    3) ПАУЗА: до следующего цикла (если включено автообновление).
 *    В режиме ПОИСК ТОЧКИ вместо цикла — непрерывный пассивный скан одного канала.
 *
 *  ВАЖНО ПРО ДИСПЛЕЙ: GyverOLED печатает текст, ЗАМЕНЯЯ целые байты буфера (8 пикселей
 *  по вертикали). Поэтому все строки текста стоят строго на y = 0, 8, 16 … 56 («страницы»
 *  дисплея), а графика рисуется ПОСЛЕ текста или в строках без текста.
 * =====================================================================================
 */

#include <Arduino.h>
#include <Wire.h>
#include <algorithm>
#include "esp_wifi.h"
#include "WiFi.h"
#include "h2_oled.h"

// ======================== НАСТРОЙКИ ========================
#define FW_VERSION       "2.1"
#define OLED_ADDR        0x3C
#define PIN_SDA          21
#define PIN_SCL          22
#define PIN_LED_ACT      14       // LED «TX» пульта — индикатор пойманных кадров
#define PIN_LED_POWER    13       // LED «POWER» пульта — режим автообновления + отклик на кнопки
#define PIN_LED_STATUS   12       // LED «СТАТУС» пульта — есть ли слабые сети (на GND: strapping-пин в LOW при старте)
#define T_LED_ALERT      4000     // сколько мигает STATUS после новой открытой сети
#define T_LED_BTN        60       // на сколько гаснет POWER при нажатии кнопки
#define PIN_NRF_CE       4        // nRF24 пульта не используется — держим в покое
#define PIN_NRF_CSN      5

#define CH_MIN           1
#define CH_MAX           13       // в РБ/ЕС разрешены каналы 1..13
#define DWELL_MS         120      // окно прослушивания одного канала, мс
#define SCAN_MS_PER_CH   150      // пассивный скан: сколько ждать маяки на канале (маяк ≈ раз в 102 мс)
#define TRACK_MS         210      // поиск точки: окно скана одного канала (≈ 2 маяка)
#define TRACK_LOST       4        // столько пропусков подряд — точка «потеряна»
#define AUTO_PERIOD_MS   8000     // период автообновления (от конца цикла до начала следующего)
#define MAX_APS          40       // максимум точек в памяти
#define MAX_KNOWN_OPEN   64       // сколько открытых сетей помнить (чтобы не тревожить повторно)

#define T_DEBOUNCE       30       // антидребезг кнопок, мс
#define T_LONG           700      // удержание — «долгое нажатие»
#define T_REPEAT_DELAY   450      // через сколько начинается автоповтор ВВЕРХ/ВНИЗ
#define T_REPEAT_RATE    120      // шаг автоповтора
#define T_REDRAW         150      // период перерисовки при «живых» данных
#define T_TOAST          1500     // сколько висит всплывающее сообщение

// Геометрия текста: шрифт 6×8, 21 символ в строке, 8 строк (y = 0..56 шагом 8)
#define COLS             21
#define ROW(n)           ((n) * 8)
#define LIST_ROWS        7        // строк списка под заголовком

// ======================== ЗУММЕР ========================
#define PIN_BUZZER       2        // база NPN-ключа зуммера пульта (через 1 кОм)
#define BUZZER_PASSIVE   true     // true — пассивный (ШИМ-тон), false — активный (вкл/выкл)
#define BUZZER_BITS      10       // разрешение ШИМ
// громкость 0..10 → скважность (10 бит); 512 = 50 % — максимум для пассивного зуммера
const uint16_t VOL_DUTY[11] = {0, 6, 12, 24, 40, 64, 96, 144, 220, 340, 512};

struct Note { uint16_t hz; uint16_t ms; };     // hz = 0 — пауза
// Готовые «мелодии» (оканчиваются нотой {0,0})
const Note SND_CLICK[]  = {{2400, 12}, {0, 0}};
const Note SND_BACK[]   = {{1500, 14}, {0, 0}};
const Note SND_LONG[]   = {{1800, 25}, {0, 25}, {2600, 35}, {0, 0}};
const Note SND_ON[]     = {{1800, 40}, {2700, 60}, {0, 0}};
const Note SND_OFF[]    = {{2700, 40}, {1800, 60}, {0, 0}};
const Note SND_ERR[]    = {{400, 90}, {0, 0}};
const Note SND_DONE[]   = {{3200, 10}, {0, 0}};
const Note SND_ALERT[]  = {{1800, 90}, {0, 40}, {2500, 90}, {0, 40}, {1800, 90}, {0, 40}, {2500, 140}, {0, 0}};
Note       sndTrack[2]  = {{2000, 18}, {0, 0}};  // пульс поиска: частота меняется на лету

// ======================== КНОПКИ ========================
enum BtnId { B_UP, B_DOWN, B_OK, B_BACK, B_AIR, B_APS, B_SND, B_SCAN, B_COUNT };
enum BtnEv { EV_NONE, EV_PRESS, EV_SHORT, EV_LONG };

struct Button {
  uint8_t  pin;
  bool     repeat;        // true — событие PRESS сразу + автоповтор; false — SHORT/LONG
  bool     pullup;        // GPIO34 не имеет внутренней подтяжки — там внешняя
  bool     stable;        // устоявшийся уровень (HIGH = отпущена)
  bool     lastRaw;
  uint32_t debT;          // когда сырой уровень последний раз менялся
  uint32_t pressT;        // когда нажата (0 — нажатие «не наше», например при старте)
  uint32_t nextRep;       // время следующего автоповтора
  bool     longDone;      // долгое нажатие уже обработано
};

Button btns[B_COUNT] = {
  // ВВЕРХ = GPIO33 (нижний ряд, 2-я слева), ВНИЗ = GPIO32 (нижний ряд, 3-я) —
  // так левая из двух кнопок листает вверх/влево, правая — вниз/вправо
  {33, true, true}, {32, true, true}, {26, false, true}, {17, false, true},
  {25, false, true}, {27, false, true}, {34, false, false}, {16, false, true},
};

// ======================== ДАННЫЕ ЭФИРА ========================
// Заполняется из promiscuous-колбэка (контекст задачи Wi-Fi), поэтому volatile.
volatile uint32_t pktCount   = 0;      // кадров на текущем канале за окно
volatile uint32_t pktTotal   = 0;      // всего кадров с запуска (для мигания LED)

float    airRate[CH_MAX + 1] = {0};    // кадров/с по каналам (сглажено)
bool     airValid = false;             // был ли хоть один полный проход

// ======================== ТОЧКИ ДОСТУПА ========================
struct ApInfo {
  char     ssid[33];      // имя (до 32 байт UTF-8 + 0), уже «очищено» для шрифта
  uint8_t  bssid[6];      // MAC точки
  int8_t   rssi;          // дБм
  uint8_t  channel;
  uint8_t  enc;           // wifi_auth_mode_t
  bool     hidden;        // скрытая сеть (SSID не вещается)
};
ApInfo   aps[MAX_APS];
int      apCount   = 0;
bool     apsValid  = false;

uint8_t  knownOpen[MAX_KNOWN_OPEN][6];   // MAC уже замеченных открытых сетей
int      knownOpenN = 0;

// ======================== ПОИСК ТОЧКИ (трекер) ========================
struct {
  bool     active = false;
  uint8_t  bssid[6];
  uint8_t  channel;
  char     ssid[33];
  float    rssi = -100;     // сглаженный уровень
  float    rssiSlow = -100; // медленное среднее — для «ближе/дальше»
  int8_t   rMin = 0, rMax = -127;
  uint8_t  misses = TRACK_LOST;
  bool     ours = false;    // текущий скан запущен трекером (а не остался от цикла)
  uint32_t nextBeep = 0;    // когда следующий писк
  uint32_t ledOff = 0;      // когда погасить LED после писка
} trk;

// ======================== СОСТОЯНИЕ ========================
enum Phase  { PH_AIR, PH_SCAN, PH_IDLE, PH_TRACK };
enum Screen { SC_MENU, SC_AIR, SC_APS, SC_DETAIL, SC_TRACK, SC_SECURITY, SC_HELP, SC_INFO };

Phase    phase      = PH_AIR;
uint8_t  airCh      = CH_MIN;     // канал, который слушаем сейчас
uint32_t phaseT     = 0;          // начало текущего окна / фазы
uint32_t cycles     = 0;          // сколько полных циклов сделано
bool     autoScan   = true;
bool     soundOn    = true;
uint8_t  volume     = 6;          // 0..10
uint8_t  sortMode   = 0;          // 0 — по сигналу, 1 — по имени, 2 — по каналу
const char* const SORT_NAMES[] = {"сигн", "имя", "канал"};

Screen   screen     = SC_MENU;
int      menuSel = 0, menuTop = 0;
int      helpTop    = 0;
uint8_t  selCh      = 6;          // курсор на экране ЭФИР
int      apSel = 0, apTop = 0;    // курсор и окно прокрутки в списке точек
uint8_t  apFilterCh = 0;          // 0 = все каналы, иначе фильтр по каналу (вход с ЭФИР)
uint8_t  selBssid[6] = {0};       // MAC выбранной точки — курсор не «прыгает» после пересканирования
bool     dirty      = true;       // экран надо перерисовать
uint32_t lastDraw   = 0;
char     toast[24]  = "";         // всплывающее сообщение в нижней строке
uint32_t toastUntil = 0;
uint32_t ledBtnUntil   = 0;       // POWER инвертирован до этого момента (отклик на кнопку)
uint32_t ledAlertUntil = 0;       // STATUS мигает до этого момента (новая открытая сеть)

H2Oled   oled(OLED_ADDR);
bool     haveOled   = false;

enum MenuId { M_AIR, M_APS, M_SEC, M_TRACK, M_SORT, M_AUTO, M_SOUND, M_VOL, M_SCAN, M_HELP, M_INFO, M_N };
const char* const MENU_ITEMS[M_N] = {
  "Загрузка эфира", "Точки доступа", "Безопасность", "Поиск точки", "Сортировка",
  "Автообновление", "Звук", "Громкость", "Сканировать", "Кнопки", "Об устройстве",
};

// Справка по кнопкам (листается ВВЕРХ/ВНИЗ). Строки ≤ 21 знакоместа.
// Кнопки названы по месту на корпусе: ряд и номер слева направо.
const char* const HELP[] = {
  "ВЕРХНИЙ РЯД (слева):",
  "1 скан  [д] автообн.",
  "2 назад [д] меню",
  "3 эфир  [д] безопасн.",
  "4 OK    [д] поиск",
  "НИЖНИЙ РЯД (слева):",
  "1 звук  [д] справка",
  "2 вверх / влево",
  "3 вниз  / вправо",
  "4 точки [д] сортир.",
  "[д] - держать 0,7 с",
};
const int HELP_N = sizeof(HELP) / sizeof(HELP[0]);

// =====================================================================================
//  ПРИЁМ: promiscuous-колбэк — только счётчик, НИЧЕГО не передаём и не храним
// =====================================================================================
void IRAM_ATTR snifferCb(void* buf, wifi_promiscuous_pkt_type_t type) {
  pktCount++;
  pktTotal++;
}

// =====================================================================================
//  ЗУММЕР: неблокирующий секвенсор нот
// =====================================================================================
const Note* sndSeq   = nullptr;   // играющая последовательность
uint8_t     sndIdx   = 0;
uint32_t    sndNoteEnd = 0;

void buzzerInit() {
#if BUZZER_PASSIVE
  ledcAttach(PIN_BUZZER, 2000, BUZZER_BITS);     // ядро 3.x: канал LEDC выбирается сам
  ledcWrite(PIN_BUZZER, 0);
#else
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
#endif
}

void buzzerTone(uint16_t hz) {
#if BUZZER_PASSIVE
  if (hz == 0) { ledcWrite(PIN_BUZZER, 0); return; }
  ledcWrite(PIN_BUZZER, 0);
  if (ledcChangeFrequency(PIN_BUZZER, hz, BUZZER_BITS)) ledcWrite(PIN_BUZZER, VOL_DUTY[volume]);
#else
  digitalWrite(PIN_BUZZER, hz ? HIGH : LOW);     // активный зуммер: частоту задаёт он сам
#endif
}

// Запустить звук (прерывает текущий). Тревога важнее: её не перебивает щелчок.
void play(const Note* seq) {
  if (!soundOn || volume == 0) return;
  if (sndSeq == SND_ALERT && seq != SND_ALERT) return;
  sndSeq = seq;
  sndIdx = 0;
  buzzerTone(seq[0].hz);
  sndNoteEnd = millis() + seq[0].ms;
}

void serviceBuzzer(uint32_t now) {
  if (!sndSeq || (int32_t)(now - sndNoteEnd) < 0) return;
  sndIdx++;
  if (sndSeq[sndIdx].ms == 0) { buzzerTone(0); sndSeq = nullptr; return; }
  buzzerTone(sndSeq[sndIdx].hz);
  sndNoteEnd = now + sndSeq[sndIdx].ms;
}

// =====================================================================================
//  ВСПОМОГАТЕЛЬНОЕ
// =====================================================================================
void showToast(const char* msg) {
  snprintf(toast, sizeof(toast), "%s", msg);
  toastUntil = millis() + T_TOAST;
}

const char* encName(uint8_t enc) {
  switch (enc) {
    case WIFI_AUTH_OPEN:            return "OPEN";
    case WIFI_AUTH_WEP:             return "WEP";
    case WIFI_AUTH_WPA_PSK:         return "WPA";
    case WIFI_AUTH_WPA2_PSK:        return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:    return "WPA/2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-E";
    case WIFI_AUTH_WPA3_PSK:        return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK:   return "WPA2/3";
    default:                        return "?";
  }
}

bool isOpen(const ApInfo& a) { return a.enc == WIFI_AUTH_OPEN; }
bool isWeak(const ApInfo& a) { return a.enc == WIFI_AUTH_WEP || a.enc == WIFI_AUTH_WPA_PSK; }
bool isWpa3(const ApInfo& a) { return a.enc == WIFI_AUTH_WPA3_PSK || a.enc == WIFI_AUTH_WPA2_WPA3_PSK; }

// Качество сигнала в % по RSSI: -100 дБм → 0 %, -50 дБм и выше → 100 %
int quality(int rssi) { return constrain(2 * (rssi + 100), 0, 100); }

// Оставляем в SSID только то, что умеет шрифт GyverOLED: ASCII и кириллицу (UTF-8 D0/D1 xx).
// Всё прочее (эмодзи, иероглифы, управляющие байты) заменяем на '?', чтобы не сбить строку.
void sanitize(const char* src, char* dst, size_t cap) {
  size_t o = 0;
  for (size_t i = 0; src[i] && o + 2 < cap; ) {
    uint8_t b = src[i];
    if (b >= 0x20 && b < 0x7F) { dst[o++] = b; i++; }
    else if ((b == 0xD0 || b == 0xD1) && ((uint8_t)src[i + 1] & 0xC0) == 0x80) {
      dst[o++] = src[i]; dst[o++] = src[i + 1]; i += 2;
    } else {
      dst[o++] = '?';
      i++;
      while (((uint8_t)src[i] & 0xC0) == 0x80) i++;   // хвост многобайтного символа
    }
  }
  dst[o] = 0;
}

// Печать строки ровно в n знакомест: обрезка по символам UTF-8 (не по байтам!) и
// добивка пробелами. printf("%-12s") считает байты, а русская буква — это 2 байта.
void printFit(const char* s, int n, bool alignRight = false) {
  int glyphs = 0, bytes = 0;
  while (s[bytes]) {
    if (((uint8_t)s[bytes] & 0xC0) != 0x80) {     // начало нового символа
      if (glyphs == n) break;
      glyphs++;
    }
    bytes++;
  }
  if (alignRight) for (int i = glyphs; i < n; i++) oled.write(' ');
  oled.write((const uint8_t*)s, bytes);
  if (!alignRight) for (int i = glyphs; i < n; i++) oled.write(' ');
}

// Помеха на канале с учётом перекрытия: канал 20 МГц задевает соседей на ±2
// (вес 1 — свой, 0.5 — ±1, 0.25 — ±2).
float interference(int c) {
  static const float w[5] = {0.25f, 0.5f, 1.0f, 0.5f, 0.25f};
  float s = 0;
  for (int d = -2; d <= 2; d++) {
    int k = c + d;
    if (k >= CH_MIN && k <= CH_MAX) s += airRate[k] * w[d + 2];
  }
  return s;
}

// Рекомендуемый канал среди неперекрывающихся 1 / 6 / 11
int bestChannel() {
  int best = 1;
  for (int c : {6, 11}) if (interference(c) < interference(best)) best = c;
  return best;
}

// Доля кадров канала от всего эфира, %
int airShare(int c) {
  float sum = 0;
  for (int k = CH_MIN; k <= CH_MAX; k++) sum += airRate[k];
  return sum > 0 ? (int)(airRate[c] * 100 / sum + 0.5f) : 0;
}

// Словесная оценка загрузки канала относительно самого занятого
const char* loadWord(int c) {
  float mx = 1;
  for (int k = CH_MIN; k <= CH_MAX; k++) mx = max(mx, airRate[k]);
  float r = airRate[c] / mx;
  return r < 0.15f ? "свободен" : r < 0.5f ? "средне" : "занят";
}

int apsOnChannel(int c) {
  int n = 0;
  for (int i = 0; i < apCount; i++) if (aps[i].channel == c) n++;
  return n;
}

int countOpen() {
  int n = 0;
  for (int i = 0; i < apCount; i++) if (isOpen(aps[i])) n++;
  return n;
}

// Видимые точки (с учётом фильтра по каналу) — индексы в aps[]
int visible(int* out) {
  int n = 0;
  for (int i = 0; i < apCount; i++)
    if (!apFilterCh || aps[i].channel == apFilterCh) out[n++] = i;
  return n;
}

// Запомнить MAC точки под курсором — чтобы после пересканирования остаться на ней
void rememberSel() {
  int vis[MAX_APS];
  int nv = visible(vis);
  if (nv) memcpy(selBssid, aps[vis[constrain(apSel, 0, nv - 1)]].bssid, 6);
}

// Найти точку selBssid среди видимых и поставить на неё курсор
void restoreSel() {
  int vis[MAX_APS];
  int nv = visible(vis);
  for (int k = 0; k < nv; k++)
    if (!memcmp(aps[vis[k]].bssid, selBssid, 6)) { apSel = k; return; }
  apSel = nv ? constrain(apSel, 0, nv - 1) : 0;
}

// Сортировка списка по выбранному режиму (скрытые сети при сортировке по имени — в конце)
void sortAps() {
  std::sort(aps, aps + apCount, [](const ApInfo& x, const ApInfo& y) {
    if (sortMode == 1) {
      if (x.hidden != y.hidden) return !x.hidden;
      int c = strcasecmp(x.ssid, y.ssid);
      if (c) return c < 0;
    } else if (sortMode == 2) {
      if (x.channel != y.channel) return x.channel < y.channel;
    }
    return x.rssi > y.rssi;
  });
  restoreSel();
}

// =====================================================================================
//  ЦИКЛ ИЗМЕРЕНИЯ (конечный автомат, вызывается из loop() без задержек)
// =====================================================================================
void startCycle() {
  WiFi.scanDelete();
  airCh = CH_MIN;
  pktCount = 0;
  esp_wifi_set_promiscuous_rx_cb(&snifferCb);
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(airCh, WIFI_SECOND_CHAN_NONE);
  phase  = PH_AIR;
  phaseT = millis();
  dirty  = true;
}

// Пересканировать по кнопке. Во время скана точек / поиска точки — нельзя (радио занято).
bool requestCycle() {
  if (phase == PH_SCAN || phase == PH_TRACK) return false;
  startCycle();
  return true;
}

// Новая открытая сеть? (по MAC; запоминаем, чтобы тревожить один раз)
bool isNewOpen(const uint8_t* mac) {
  for (int i = 0; i < knownOpenN; i++) if (!memcmp(knownOpen[i], mac, 6)) return false;
  if (knownOpenN < MAX_KNOWN_OPEN) memcpy(knownOpen[knownOpenN++], mac, 6);
  return true;
}

// Сохранить результаты асинхронного скана в aps[]
void collectScan(int n) {
  apCount = 0;
  int newOpen = 0;
  const char* newOpenName = "";
  for (int i = 0; i < n && apCount < MAX_APS; i++) {
    ApInfo& a = aps[apCount];
    String s = WiFi.SSID(i);
    a.hidden = s.length() == 0;
    if (a.hidden) strcpy(a.ssid, "<скрытая>");
    else          sanitize(s.c_str(), a.ssid, sizeof(a.ssid));
    memcpy(a.bssid, WiFi.BSSID(i), 6);
    a.rssi    = WiFi.RSSI(i);
    a.channel = WiFi.channel(i);
    a.enc     = WiFi.encryptionType(i);
    if (isOpen(a) && isNewOpen(a.bssid)) { newOpen++; newOpenName = a.ssid; }
    apCount++;
  }
  WiFi.scanDelete();
  apsValid = true;
  sortAps();

  if (newOpen) {                       // тревога: в эфире появилась незащищённая сеть
    char m[24];
    if (newOpen == 1) snprintf(m, sizeof(m), "! %s", newOpenName);
    else              snprintf(m, sizeof(m), "! новых открытых: %d", newOpen);
    showToast(m);
    play(SND_ALERT);
    ledAlertUntil = millis() + T_LED_ALERT;   // STATUS быстро мигает
    Serial.printf(">>> Новых открытых сетей: %d\n", newOpen);
  }
}

void printSerial();

// --- режим поиска точки ---
void startTrackScan() {
  WiFi.scanNetworks(true, true, true, TRACK_MS, trk.channel);   // только канал точки, пассивно
  trk.ours = true;
}

void trackSample(int n) {
  bool found = false;
  for (int i = 0; i < n; i++) {
    if (memcmp(WiFi.BSSID(i), trk.bssid, 6)) continue;
    int r = WiFi.RSSI(i);
    if (trk.misses >= TRACK_LOST) trk.rssi = trk.rssiSlow = r;   // после потери — без инерции
    trk.rssi     = trk.rssi * 0.5f + r * 0.5f;
    trk.rssiSlow = trk.rssiSlow * 0.85f + r * 0.15f;
    trk.rMin = min<int>(trk.rMin, r);
    trk.rMax = max<int>(trk.rMax, r);
    found = true;
    break;
  }
  trk.misses = found ? 0 : min<int>(trk.misses + 1, TRACK_LOST);
  WiFi.scanDelete();
  dirty = true;
}

void enterTrack(const ApInfo& a) {
  memcpy(trk.bssid, a.bssid, 6);
  trk.channel = a.channel;
  strcpy(trk.ssid, a.ssid);
  trk.rssi = trk.rssiSlow = a.rssi;
  trk.rMin = trk.rMax = a.rssi;
  trk.misses = 0;
  trk.active = true;
  // Если уже были в поиске — идущий скан наш (его результат просто не совпадёт по MAC).
  // Иначе мог остаться скан цикла — дождёмся его и сохраним как обычный список.
  if (phase != PH_TRACK) trk.ours = false;
  trk.nextBeep = millis();
  if (phase == PH_AIR) esp_wifi_set_promiscuous(false);
  phase = PH_TRACK;
  screen = SC_TRACK;
}

void exitTrack() {
  trk.active = false;                  // фаза PH_TRACK сама дождётся конца скана и запустит цикл
  buzzerTone(0);
}

void serviceCycle(uint32_t now) {
  switch (phase) {
    case PH_AIR:
      if (now - phaseT >= DWELL_MS) {
        // окно канала закончено → кадры/с, сглаживание (новое значение весит 50 %)
        float rate = pktCount * 1000.0f / DWELL_MS;
        airRate[airCh] = airValid ? (airRate[airCh] + rate) / 2 : rate;
        dirty = true;
        if (airCh < CH_MAX) {
          airCh++;
          pktCount = 0;
          esp_wifi_set_channel(airCh, WIFI_SECOND_CHAN_NONE);
          phaseT = now;
        } else {
          esp_wifi_set_promiscuous(false);
          airValid = true;
          WiFi.scanNetworks(true /*async*/, true /*скрытые*/, true /*ПАССИВНО*/, SCAN_MS_PER_CH);
          phase  = PH_SCAN;
          phaseT = now;
        }
      }
      break;

    case PH_SCAN: {
      int n = WiFi.scanComplete();          // -1 = ещё идёт, -2 = ошибка, ≥0 = готово
      if (n == WIFI_SCAN_RUNNING) break;
      if (n >= 0) collectScan(n);
      cycles++;
      printSerial();
      play(SND_DONE);
      phase  = PH_IDLE;
      phaseT = now;
      dirty  = true;
      break;
    }

    case PH_IDLE:
      if (autoScan && now - phaseT >= AUTO_PERIOD_MS) startCycle();
      break;

    case PH_TRACK: {
      int n = WiFi.scanComplete();
      if (n == WIFI_SCAN_RUNNING) break;
      if (n >= 0) {
        if (trk.ours) trackSample(n);   // наш замер
        else          collectScan(n);   // остался скан от цикла — тоже пригодится
      }
      if (trk.active) startTrackScan();
      else { WiFi.scanDelete(); startCycle(); }   // вышли из поиска — обычный цикл
      break;
    }
  }

  // Пульс поиска: чем сильнее сигнал, тем чаще и выше писк. LED TX мигает вместе с ним.
  if (phase == PH_TRACK && trk.active) {
    bool lost = trk.misses >= TRACK_LOST;
    if (!lost && (int32_t)(now - trk.nextBeep) >= 0) {
      int q = quality((int)trk.rssi);
      sndTrack[0].hz = 1200 + q * 25;
      play(sndTrack);
      trk.nextBeep = now + map(q, 0, 100, 1100, 70);
      trk.ledOff   = now + 30;              // TX вспыхивает вместе с писком (см. serviceLeds)
    }
  }
}

// =====================================================================================
//  СВЕТОДИОДЫ — вся логика в одном месте, вызывается из loop()
// =====================================================================================
void serviceLeds(uint32_t now) {
  // POWER: авто ВКЛ — горит, ручной режим — мигает 1 Гц; нажатие кнопки — короткое гашение
  bool pwr = autoScan ? true : ((now / 500) & 1);
  if ((int32_t)(now - ledBtnUntil) < 0) pwr = !pwr;
  digitalWrite(PIN_LED_POWER, pwr);

  // TX: что сейчас делает приёмник
  bool tx = false;
  switch (phase) {
    case PH_AIR:   tx = pktTotal & 0x08; break;                 // мерцание в такт кадрам
    case PH_SCAN:  tx = (now / 100) & 1; break;                 // 5 Гц — идёт скан точек
    case PH_TRACK: tx = (int32_t)(now - trk.ledOff) < 0; break; // вспышка с писком
    case PH_IDLE:  tx = false; break;
  }
  digitalWrite(PIN_LED_ACT, tx);

  // STATUS: безопасность эфира
  bool weak = false;
  for (int i = 0; i < apCount && !weak; i++) weak = isOpen(aps[i]) || aps[i].enc == WIFI_AUTH_WEP;
  bool st = (int32_t)(now - ledAlertUntil) < 0 ? ((now / 80) & 1) : weak;
  digitalWrite(PIN_LED_STATUS, st);
}

// Прогресс текущего цикла 0..100 % (для полоски в заголовке)
int cycleProgress(uint32_t now) {
  const uint32_t airTotal  = DWELL_MS * (CH_MAX - CH_MIN + 1);
  const uint32_t scanTotal = SCAN_MS_PER_CH * (CH_MAX - CH_MIN + 1);
  uint32_t done;
  if (phase == PH_AIR) done = (airCh - CH_MIN) * DWELL_MS + min<uint32_t>(now - phaseT, DWELL_MS);
  else if (phase == PH_SCAN) done = airTotal + min<uint32_t>(now - phaseT, scanTotal);
  else return 100;
  return done * 100 / (airTotal + scanTotal);
}

// =====================================================================================
//  ВЫВОД В SERIAL (после каждого цикла)
// =====================================================================================
void printSerial() {
  Serial.printf("\n=== ЦИКЛ %lu | ЭФИР (кадров/с) | лучший канал: %d ===\n",
                (unsigned long)cycles, bestChannel());
  float mx = 1;
  for (int c = CH_MIN; c <= CH_MAX; c++) mx = max(mx, airRate[c]);
  for (int c = CH_MIN; c <= CH_MAX; c++) {
    Serial.printf("CH%2d: %5.0f  %3d%%  ", c, airRate[c], airShare(c));
    int bars = airRate[c] * 20 / mx;
    for (int b = 0; b < bars; b++) Serial.print('#');
    Serial.println();
  }
  Serial.printf("=== ТОЧКИ ДОСТУПА: %d (сортировка: %s) ===\n", apCount, SORT_NAMES[sortMode]);
  for (int i = 0; i < apCount; i++) {
    const ApInfo& a = aps[i];
    Serial.printf("%2d) %02X:%02X:%02X:%02X:%02X:%02X  CH%-2d %4d dBm  %-6s  %s%s\n",
                  i + 1, a.bssid[0], a.bssid[1], a.bssid[2], a.bssid[3], a.bssid[4], a.bssid[5],
                  a.channel, a.rssi, encName(a.enc), a.ssid, isOpen(a) ? "  <-- OPEN!" : "");
  }
  Serial.printf("Открытых (без пароля) сетей рядом: %d\n", countOpen());
}

// =====================================================================================
//  ОТРИСОВКА
// =====================================================================================
// Заголовок: инвертированная полоса в строке 0. Справа — индикаторы:
// «*» идёт измерение, «А» автообновление, «З» звук. Снизу полосы — прогресс цикла.
void drawHeader(const char* title) {
  oled.fillRect(0, 0, 128, 8, SSD1306_WHITE);
  oled.setTextColor(SSD1306_BLACK);
  oled.setCursor(0, 0);
  printFit(title, 17);
  char st[8];
  snprintf(st, sizeof(st), "%s%s%s", (phase == PH_AIR || phase == PH_SCAN) ? "*" : " ",
           autoScan ? "А" : " ", soundOn ? "З" : " ");
  oled.setCursor(128 - 6 * 3, 0);
  printFit(st, 3, true);
  oled.setTextColor(SSD1306_WHITE);
  if (phase == PH_AIR || phase == PH_SCAN)
    oled.fillRect(0, 7, cycleProgress(millis()) * 128 / 100, 1, SSD1306_BLACK);
}

// Строка списка/меню; выбранная — инвертирована на всю ширину
void beginRow(int row, bool selected) {
  if (selected) oled.fillRect(0, ROW(row), 126, 8, SSD1306_WHITE);
  oled.setTextColor(selected ? SSD1306_BLACK : SSD1306_WHITE);
  oled.setCursor(0, ROW(row));
}
void endRow() { oled.setTextColor(SSD1306_WHITE); }

// Полоса прокрутки справа (x = 127), если элементов больше, чем строк
void drawScrollbar(int top, int shown, int total) {
  if (total <= shown) return;
  int h = 56;
  int barH = max(4, h * shown / total);
  int barY = 8 + (h - barH) * top / (total - shown);
  oled.fillRect(127, barY, 1, barH, SSD1306_WHITE);
}

// Держать курсор в окне прокрутки
void keepInView(int sel, int& top, int total, int rows) {
  if (sel < top) top = sel;
  if (sel >= top + rows) top = sel - rows + 1;
  top = constrain(top, 0, max(0, total - rows));
}

void drawMenu() {
  drawHeader("H2 Wi-Fi СКАНЕР");
  keepInView(menuSel, menuTop, M_N, LIST_ROWS);
  for (int r = 0; r < LIST_ROWS && menuTop + r < M_N; r++) {
    int i = menuTop + r;
    beginRow(r + 1, i == menuSel);
    oled.print(i == menuSel ? ">" : " ");
    printFit(MENU_ITEMS[i], 14);
    // справа у пунктов — значение / краткая сводка
    char v[8] = "";
    switch (i) {
      case M_AIR:   if (airValid) snprintf(v, sizeof(v), "к%d", bestChannel()); break;
      case M_APS:   if (apsValid) snprintf(v, sizeof(v), "%d", apCount); break;
      case M_SEC:   if (apsValid) snprintf(v, sizeof(v), "!%d", countOpen()); break;
      case M_SORT:  snprintf(v, sizeof(v), "%s", SORT_NAMES[sortMode]); break;
      case M_AUTO:  snprintf(v, sizeof(v), "%s", autoScan ? "ВКЛ" : "ВЫК"); break;
      case M_SOUND: snprintf(v, sizeof(v), "%s", soundOn ? "ВКЛ" : "ВЫК"); break;
      case M_VOL:   snprintf(v, sizeof(v), "%d", volume); break;
    }
    printFit(v, 5, true);
    endRow();
  }
  drawScrollbar(menuTop, LIST_ROWS, M_N);
}

// Экран ЭФИР: 13 столбиков (y 10..45), ось, курсор под выбранным каналом,
// внизу — данные выбранного канала.
void drawAir() {
  char s[32];
  if (airValid) snprintf(s, sizeof(s), "ЭФИР лучший к%d", bestChannel());
  else          snprintf(s, sizeof(s), "ЭФИР");
  drawHeader(s);

  // Сначала текст нижней строки, потом графика — чтобы не стереть её.
  oled.setCursor(0, ROW(7));
  if (airValid || airRate[selCh] > 0) {
    snprintf(s, sizeof(s), "к%-2d %4.0f/с %2d%% т%-2d", selCh, airRate[selCh], airShare(selCh),
             apsOnChannel(selCh));
    printFit(s, COLS);
  } else {
    printFit("слушаю эфир...", COLS);
  }

  float mx = 1;
  for (int c = CH_MIN; c <= CH_MAX; c++) mx = max(mx, airRate[c]);
  const int x0 = 2, step = 9, bw = 7, yBase = 45, hMax = 35;
  for (int c = CH_MIN; c <= CH_MAX; c++) {
    int x = x0 + (c - 1) * step;
    int h = (int)(airRate[c] * hMax / mx + 0.5f);
    if (airRate[c] > 0 && h == 0) h = 1;                 // хоть точка, если кадры были
    if (c == selCh) oled.drawRect(x - 1, yBase - hMax - 1, bw + 2, hMax + 2, SSD1306_WHITE);
    if (h > 0) oled.fillRect(x, yBase - h + 1, bw, h, SSD1306_WHITE);
    oled.drawLine(x, 47, x + bw - 1, 47, SSD1306_WHITE);  // ось
    if (c == 1 || c == 6 || c == 11) oled.drawLine(x + bw / 2, 48, x + bw / 2, 49, SSD1306_WHITE);
    if (phase == PH_AIR && c == airCh) oled.fillRect(x + 2, 9, 3, 2, SSD1306_WHITE);  // слушаем сейчас
  }
  int cx = x0 + (selCh - 1) * step + bw / 2;              // треугольник-курсор (y 51..53)
  for (int i = 0; i < 3; i++) oled.drawLine(cx - i, 51 + i, cx + i, 51 + i, SSD1306_WHITE);
}

void drawApList() {
  int vis[MAX_APS];
  int nv = visible(vis);
  char hdr[28];
  if (apFilterCh) snprintf(hdr, sizeof(hdr), "ТОЧКИ к%d: %d", apFilterCh, nv);
  else            snprintf(hdr, sizeof(hdr), "ТОЧКИ %d  %s", nv, SORT_NAMES[sortMode]);
  drawHeader(hdr);

  if (nv == 0) {
    oled.setCursor(0, ROW(3));
    printFit(apsValid ? " точек не найдено" : " сканирую...", COLS);
    return;
  }
  keepInView(apSel, apTop, nv, LIST_ROWS);
  for (int r = 0; r < LIST_ROWS && apTop + r < nv; r++) {
    const ApInfo& a = aps[vis[apTop + r]];
    beginRow(r + 1, apTop + r == apSel);
    // формат: [!]ИМЯ(12) КК -RRR  = 1+12+1+2+1+4 = 21 знакоместо
    oled.write(isOpen(a) ? '!' : isWeak(a) ? '~' : ' ');
    printFit(a.ssid, 12);
    oled.printf(" %2d%5d", a.channel, a.rssi);
    endRow();
  }
  drawScrollbar(apTop, LIST_ROWS, nv);
}

// «Палочки» уровня сигнала, как на телефоне: 5 штук, правый нижний угол в (x, yBottom)
void drawSignalBars(int x, int yBottom, int q) {
  for (int i = 0; i < 5; i++) {
    int h = 2 + i * 3 / 2;
    int bx = x + i * 6, by = yBottom - h;
    if (q > i * 20) oled.fillRect(bx, by, 4, h + 1, SSD1306_WHITE);
    else            oled.drawRect(bx, by, 4, h + 1, SSD1306_WHITE);
  }
}

void drawDetail() {
  int vis[MAX_APS];
  int nv = visible(vis);
  if (nv == 0) { screen = SC_APS; drawApList(); return; }
  apSel = constrain(apSel, 0, nv - 1);
  const ApInfo& a = aps[vis[apSel]];

  char s[40];
  snprintf(s, sizeof(s), "ТОЧКА %d/%d", apSel + 1, nv);
  drawHeader(s);

  oled.setCursor(0, ROW(1)); printFit(a.ssid, COLS);
  oled.setCursor(0, ROW(2));
  snprintf(s, sizeof(s), "%02X:%02X:%02X:%02X:%02X:%02X", a.bssid[0], a.bssid[1], a.bssid[2],
           a.bssid[3], a.bssid[4], a.bssid[5]);
  printFit(s, COLS);
  oled.setCursor(0, ROW(3));
  snprintf(s, sizeof(s), "Канал %-2d %-6s %s", a.channel, encName(a.enc), a.hidden ? "скр" : "");
  printFit(s, COLS);
  oled.setCursor(0, ROW(4));
  snprintf(s, sizeof(s), "%4d дБм %3d%%", a.rssi, quality(a.rssi));
  printFit(s, 14);                      // справа место под «палочки»
  oled.setCursor(0, ROW(5));
  printFit(isOpen(a) ? "! ОТКРЫТАЯ, без пароля" : isWeak(a) ? "~ слабая защита" :
           isWpa3(a) ? "защита: отличная" : "защита: нормальная", COLS);
  oled.setCursor(0, ROW(6));
  snprintf(s, sizeof(s), "Канал: %s %d%%", loadWord(a.channel), airShare(a.channel));
  printFit(s, COLS);
  oled.setCursor(0, ROW(7));
  printFit("держи OK - поиск", COLS);

  drawSignalBars(94, 39, quality(a.rssi));
}

// ПОИСК ТОЧКИ: крупный RSSI, «ближе/дальше», шкала, мин/макс
void drawTrack() {
  char s[32];
  snprintf(s, sizeof(s), "ПОИСК к%d", trk.channel);
  drawHeader(s);
  oled.setCursor(0, ROW(1)); printFit(trk.ssid, COLS);

  bool lost = trk.misses >= TRACK_LOST;
  int r = (int)lroundf(trk.rssi), q = quality(r);
  oled.setTextSize(3);                              // крупные цифры на строках 2..4
  oled.setCursor(0, ROW(2));
  if (lost) oled.print("---");
  else      oled.printf("%d", r);
  oled.setTextSize(1);
  oled.setCursor(80, ROW(2)); printFit("дБм", 7);
  oled.setCursor(80, ROW(3));
  float d = trk.rssi - trk.rssiSlow;                // тренд: быстрое среднее против медленного
  printFit(lost ? "нет" : d > 1.5f ? "БЛИЖЕ" : d < -1.5f ? "дальше" : "=", 7);
  oled.setCursor(80, ROW(4));
  snprintf(s, sizeof(s), "%d%%", lost ? 0 : q);
  printFit(s, 7);

  oled.setCursor(0, ROW(7));
  snprintf(s, sizeof(s), "мин%4d  макс%4d", trk.rMin, trk.rMax);
  printFit(s, COLS);

  // шкала качества сигнала (строка 6 — только графика)
  oled.drawRect(0, 49, 128, 6, SSD1306_WHITE);
  if (!lost) oled.fillRect(1, 50, q * 126 / 100, 4, SSD1306_WHITE);
}

void drawSecurity() {
  drawHeader("БЕЗОПАСНОСТЬ");
  int nOpen = 0, nWep = 0, nWpa = 0, nWpa3 = 0, nHid = 0;
  for (int i = 0; i < apCount; i++) {
    const ApInfo& a = aps[i];
    if (isOpen(a)) nOpen++;
    else if (a.enc == WIFI_AUTH_WEP) nWep++;
    else if (isWpa3(a)) nWpa3++;
    else nWpa++;
    if (a.hidden) nHid++;
  }
  struct { const char* name; int v; } rows[] = {
    {"Всего точек", apCount}, {"! Открытых", nOpen}, {"~ WEP (взлом.)", nWep},
    {"WPA/WPA2", nWpa}, {"WPA3", nWpa3}, {"Скрытых", nHid},
  };
  for (int i = 0; i < 6; i++) {
    oled.setCursor(0, ROW(i + 1));
    printFit(rows[i].name, 16);
    oled.printf("%5d", rows[i].v);
  }
  oled.setCursor(0, ROW(7));
  printFit(!apsValid ? "нет данных" : (nOpen || nWep) ? "Риск: есть слабые!" : "Риск: низкий", COLS);
}

void drawHelp() {
  drawHeader("КНОПКИ");
  for (int r = 0; r < LIST_ROWS && helpTop + r < HELP_N; r++) {
    oled.setCursor(0, ROW(r + 1));
    printFit(HELP[helpTop + r], COLS);
  }
  drawScrollbar(helpTop, LIST_ROWS, HELP_N);
}

void drawInfo() {
  drawHeader("ОБ УСТРОЙСТВЕ");
  uint32_t t = millis() / 1000;
  char s[32];
  oled.setCursor(0, ROW(1)); printFit("H2 Wi-Fi Scanner v" FW_VERSION, COLS);
  oled.setCursor(0, ROW(2)); printFit("только приём (пассив)", COLS);
  oled.setCursor(0, ROW(3));
  snprintf(s, sizeof(s), "Работает %02lu:%02lu:%02lu", (unsigned long)(t / 3600),
           (unsigned long)(t / 60 % 60), (unsigned long)(t % 60));
  printFit(s, COLS);
  oled.setCursor(0, ROW(4)); snprintf(s, sizeof(s), "Циклов: %lu", (unsigned long)cycles); printFit(s, COLS);
  oled.setCursor(0, ROW(5)); snprintf(s, sizeof(s), "Кадров: %lu", (unsigned long)pktTotal); printFit(s, COLS);
  oled.setCursor(0, ROW(6)); snprintf(s, sizeof(s), "ОЗУ своб.: %u КБ", (unsigned)(ESP.getFreeHeap() / 1024)); printFit(s, COLS);
  oled.setCursor(0, ROW(7)); snprintf(s, sizeof(s), "Открытых всего: %d", knownOpenN); printFit(s, COLS);
}

// Всплывающее сообщение поверх нижней строки (инверсия), рисуется последним
void drawToast() {
  if (!toast[0] || (int32_t)(millis() - toastUntil) >= 0) { toast[0] = 0; return; }
  oled.fillRect(0, ROW(7), 128, 8, SSD1306_WHITE);
  oled.setTextColor(SSD1306_BLACK);
  oled.setCursor(0, ROW(7));
  printFit(toast, COLS);
  oled.setTextColor(SSD1306_WHITE);
}

void render() {
  if (!haveOled) return;
  oled.clearDisplay();
  oled.setTextSize(1);
  switch (screen) {
    case SC_MENU:     drawMenu();     break;
    case SC_AIR:      drawAir();      break;
    case SC_APS:      drawApList();   break;
    case SC_DETAIL:   drawDetail();   break;
    case SC_TRACK:    drawTrack();    break;
    case SC_SECURITY: drawSecurity(); break;
    case SC_HELP:     drawHelp();     break;
    case SC_INFO:     drawInfo();     break;
  }
  drawToast();
  oled.display();
}

// =====================================================================================
//  КНОПКИ И НАВИГАЦИЯ
// =====================================================================================
// Опрос кнопки. ВВЕРХ/ВНИЗ: PRESS сразу и автоповтором. Остальные: SHORT по отпусканию,
// LONG — как только удержание дошло до T_LONG (отпускание после этого ничего не шлёт).
BtnEv pollButton(Button& b, uint32_t now) {
  bool raw = digitalRead(b.pin);
  if (raw != b.lastRaw) { b.lastRaw = raw; b.debT = now; }
  if (now - b.debT > T_DEBOUNCE && raw != b.stable) {
    b.stable = raw;
    if (raw == LOW) {                                  // нажали
      b.pressT = now;
      b.longDone = false;
      if (b.repeat) { b.nextRep = now + T_REPEAT_DELAY; return EV_PRESS; }
    } else {                                           // отпустили
      bool wasOurs = b.pressT != 0;
      b.pressT = 0;
      if (!b.repeat && wasOurs && !b.longDone) return EV_SHORT;
    }
  }
  if (b.stable == LOW && b.pressT) {
    if (b.repeat && (int32_t)(now - b.nextRep) >= 0) { b.nextRep = now + T_REPEAT_RATE; return EV_PRESS; }
    if (!b.repeat && !b.longDone && now - b.pressT >= T_LONG) { b.longDone = true; return EV_LONG; }
  }
  return EV_NONE;
}

void openApList(uint8_t filterCh) {
  apFilterCh = filterCh;
  apSel = apTop = 0;
  rememberSel();
  screen = SC_APS;
}

void toggleSound() {
  soundOn = !soundOn;
  if (soundOn) play(SND_ON); else buzzerTone(0);
  showToast(soundOn ? "Звук: ВКЛ" : "Звук: ВЫКЛ");
}

void toggleAuto() {
  autoScan = !autoScan;
  play(autoScan ? SND_ON : SND_OFF);
  showToast(autoScan ? "Автообновление: ВКЛ" : "Автообновление: ВЫКЛ");
  if (autoScan && phase == PH_IDLE) startCycle();
}

void nextSort() {
  sortMode = (sortMode + 1) % 3;
  sortAps();
  char m[24];
  snprintf(m, sizeof(m), "Сортировка: %s", SORT_NAMES[sortMode]);
  showToast(m);
  play(SND_LONG);
}

void doRescan() {
  if (requestCycle()) { play(SND_CLICK); showToast("Сканирую..."); }
  else play(SND_ERR);                                // радио занято (скан точек / поиск)
}

// Поиск точки под курсором (или выбранной ранее)
void trackSelected() {
  int vis[MAX_APS];
  int nv = visible(vis);
  if (!nv) { play(SND_ERR); showToast("Нет точек"); return; }
  play(SND_LONG);
  enterTrack(aps[vis[constrain(apSel, 0, nv - 1)]]);
}

void leaveScreen(Screen to) {
  if (screen == SC_TRACK && to != SC_TRACK) exitTrack();
  screen = to;
}

void onButton(BtnId id, BtnEv ev) {
  int vis[MAX_APS];
  int nv = visible(vis);
  bool up   = id == B_UP   && ev == EV_PRESS;
  bool down = id == B_DOWN && ev == EV_PRESS;
  bool ok   = id == B_OK   && ev == EV_SHORT;
  bool back = id == B_BACK && ev == EV_SHORT;

  // ---- глобальные действия (с любого экрана) ----
  if (id == B_BACK && ev == EV_LONG) { play(SND_LONG); leaveScreen(SC_MENU); return; }
  if (id == B_AIR  && ev == EV_SHORT) { play(SND_CLICK); leaveScreen(SC_AIR); return; }
  if (id == B_AIR  && ev == EV_LONG)  { play(SND_LONG);  leaveScreen(SC_SECURITY); return; }
  if (id == B_APS  && ev == EV_SHORT) { play(SND_CLICK); leaveScreen(SC_APS); openApList(0); return; }
  if (id == B_APS  && ev == EV_LONG)  { nextSort(); return; }
  if (id == B_SND  && ev == EV_SHORT) { toggleSound(); return; }
  if (id == B_SND  && ev == EV_LONG)  { play(SND_LONG); helpTop = 0; leaveScreen(SC_HELP); return; }
  if (id == B_SCAN && ev == EV_SHORT) { doRescan(); return; }
  if (id == B_SCAN && ev == EV_LONG)  { toggleAuto(); return; }

  // ---- щелчок на навигацию ----
  if (up || down || ok) play(SND_CLICK);
  if (back) play(SND_BACK);

  switch (screen) {
    case SC_MENU:
      if (up)   menuSel = (menuSel + M_N - 1) % M_N;
      if (down) menuSel = (menuSel + 1) % M_N;
      if (ok) {
        switch (menuSel) {
          case M_AIR:   screen = SC_AIR; break;
          case M_APS:   openApList(0); break;
          case M_SEC:   screen = SC_SECURITY; break;
          case M_TRACK: apFilterCh = 0; restoreSel(); trackSelected(); break;
          case M_SORT:  nextSort(); break;
          case M_AUTO:  toggleAuto(); break;
          case M_SOUND: toggleSound(); break;
          case M_VOL:   volume = volume >= 10 ? 2 : volume + 2; play(SND_ON); break;
          case M_SCAN:  doRescan(); break;
          case M_HELP:  helpTop = 0; screen = SC_HELP; break;
          case M_INFO:  screen = SC_INFO; break;
        }
      }
      break;

    case SC_AIR:
      if (up)   selCh = selCh > CH_MIN ? selCh - 1 : CH_MAX;   // ВВЕРХ = канал влево
      if (down) selCh = selCh < CH_MAX ? selCh + 1 : CH_MIN;   // ВНИЗ  = канал вправо
      if (ok)   openApList(selCh);                            // точки только этого канала
      if (id == B_OK && ev == EV_LONG) { selCh = bestChannel(); play(SND_LONG); }  // к лучшему каналу
      if (back) screen = SC_MENU;
      break;

    case SC_APS:
      if (nv && up)   { apSel = (apSel + nv - 1) % nv; rememberSel(); }
      if (nv && down) { apSel = (apSel + 1) % nv;      rememberSel(); }
      if (nv && ok)   screen = SC_DETAIL;
      if (id == B_OK && ev == EV_LONG) trackSelected();
      if (back)       screen = apFilterCh ? SC_AIR : SC_MENU;
      break;

    case SC_DETAIL:              // ВВЕРХ/ВНИЗ листают карточки соседних точек
      if (nv && up)   { apSel = (apSel + nv - 1) % nv; rememberSel(); }
      if (nv && down) { apSel = (apSel + 1) % nv;      rememberSel(); }
      if (id == B_OK && ev == EV_LONG) trackSelected();
      if (back || ok) screen = SC_APS;
      break;

    case SC_TRACK:               // ВВЕРХ/ВНИЗ — искать соседнюю точку из списка
      if (nv && (up || down)) {
        apSel = (apSel + (up ? nv - 1 : 1)) % nv;
        rememberSel();
        enterTrack(aps[vis[apSel]]);
      }
      if (back || ok) leaveScreen(SC_DETAIL);
      break;

    case SC_HELP:
      if (up)   helpTop = max(0, helpTop - 1);
      if (down) helpTop = min(max(0, HELP_N - LIST_ROWS), helpTop + 1);
      if (back || ok) screen = SC_MENU;
      break;

    case SC_SECURITY:
    case SC_INFO:
      if (back || ok) screen = SC_MENU;
      break;
  }
}

// =====================================================================================
//  SETUP / LOOP
// =====================================================================================
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println(F("\nH2 Wi-Fi Scanner v" FW_VERSION " — пассивный анализатор эфира"));

  buzzerInit();                   // зуммер — сразу в тишину
  // Периферия пульта, которая здесь не нужна, — в безопасное состояние
  pinMode(PIN_NRF_CE, OUTPUT);    digitalWrite(PIN_NRF_CE, LOW);
  pinMode(PIN_NRF_CSN, OUTPUT);   digitalWrite(PIN_NRF_CSN, HIGH);
  pinMode(PIN_LED_ACT, OUTPUT);   digitalWrite(PIN_LED_ACT, LOW);
  pinMode(PIN_LED_POWER, OUTPUT); digitalWrite(PIN_LED_POWER, HIGH);
  pinMode(PIN_LED_STATUS, OUTPUT); digitalWrite(PIN_LED_STATUS, LOW);
  // Проверка светодиодов при включении: по очереди POWER → TX → STATUS
  for (int p : {PIN_LED_POWER, PIN_LED_ACT, PIN_LED_STATUS}) {
    digitalWrite(p, HIGH); delay(150); digitalWrite(p, LOW);
  }
  digitalWrite(PIN_LED_POWER, HIGH);

  // Кнопки: стартуем с фактического уровня; зажатая при включении кнопка
  // не даёт ложного нажатия (pressT = 0 — отпускание будет проигнорировано)
  for (auto& b : btns) {
    pinMode(b.pin, b.pullup ? INPUT_PULLUP : INPUT);
    b.lastRaw = b.stable = digitalRead(b.pin);
    b.debT = 0;
    b.pressT = 0;
  }

  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(400000);          // 400 кГц: кадр 1 КБ уходит за ~25 мс вместо ~100 мс
  haveOled = oled.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR);
  Wire.setClock(400000);          // GyverOLED в init() может переинициализировать шину
  Serial.println(haveOled ? F("OLED: найден") : F("OLED: нет (работаю через Serial)"));
  if (haveOled) {
    oled.clearDisplay();
    oled.setTextSize(2);
    oled.setCursor(4, 8);   oled.print(F("Wi-Fi"));
    oled.setCursor(4, 24);  oled.print(F("СКАНЕР"));
    oled.setTextSize(1);
    oled.setCursor(4, 48);  oled.print(F("только приём v" FW_VERSION));
    oled.display();
  }
  play(SND_ON);                   // приветствие
  uint32_t t0 = millis();
  while (millis() - t0 < 1200) { serviceBuzzer(millis()); delay(2); }

  // Wi-Fi в режиме станции, но никуда НЕ подключаемся — используется только приёмник
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);
  Serial.println(F("Кнопки, верхний ряд слева: СКАН(16) НАЗАД(17) ЭФИР(25) OK(26)"));
  Serial.println(F("        нижний ряд слева:  ЗВУК(34) ВВЕРХ(33) ВНИЗ(32) ТОЧКИ(27)"));

  startCycle();
}

void loop() {
  uint32_t now = millis();

  serviceCycle(now);              // измерение идёт «в фоне», без задержек
  serviceBuzzer(now);             // звуки тоже

  for (int i = 0; i < B_COUNT; i++) {
    BtnEv ev = pollButton(btns[i], now);
    if (ev != EV_NONE) {
      // журнал нажатий в Serial — удобно проверить, какая кнопка на каком GPIO
      Serial.printf("[КНОПКА] GPIO%d %s\n", btns[i].pin,
                    ev == EV_LONG ? "удержание" : ev == EV_PRESS ? "нажата" : "коротко");
      onButton((BtnId)i, ev);
      dirty = true;
      ledBtnUntil = now + T_LED_BTN;
    }
  }
  serviceLeds(now);               // светодиоды — по текущему состоянию

  // Перерисовка: сразу после нажатия/новых данных, а во время измерения и при
  // всплывающем сообщении — ещё и периодически
  bool live = phase != PH_IDLE || screen == SC_INFO || toast[0];
  if (dirty || (live && now - lastDraw >= T_REDRAW)) {
    render();
    dirty = false;
    lastDraw = now;
  }
  delay(1);                        // отдаём время задачам Wi-Fi
}
