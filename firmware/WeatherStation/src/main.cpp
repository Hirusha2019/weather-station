#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ArduinoOTA.h>
#include <esp_system.h>

#include "weather_station_config.h"
#include "wifi_secrets.h"
#include "lcd_display.h"
#include "sensors_env.h"
#include "sensors_rain.h"
#include "sensors_wind.h"
#include "station_io.h"
#include "network.h"
#include "firebase_sync.h"

namespace {
constexpr uint32_t STATUS_LED_PERIOD_MS = 5000;
constexpr uint32_t STATUS_LED_PULSE_MS = 30;
uint32_t statusLedLastPulseMs = 0;
uint32_t statusLedTurnedOnMs = 0;
bool statusLedOn = false;

WebServer server(80);
bool webServerStarted = false;
bool otaStarted = false;
unsigned long lastWiFiAttemptMs = 0;
uint32_t lastNtpAttemptMs = 0;
uint32_t lastLogMs = 0;
uint32_t lastWuUploadMs = 0;
uint32_t lastRainDateKey = 0;
bool ntpSynced = false;
String developerSessionToken;
uint32_t developerSessionCreatedMs = 0;
float previousRainEstimateMm = NAN;
float dailyRainMm = 0.0f;

struct SensorReadings {
  float temp = NAN;
  float humidity = NAN;
  float pressure = NAN;
  uint16_t voc = 0;
  int light = 0;
  float uv = NAN;
  float battery = NAN;
  float windSpeed = 0;
  float windDirection = 0;
  bool raining = false;
  float rainMass = NAN;
  int tofDistanceMm = -1;
  float rainLevelMm = NAN;
  float rainMassMm = NAN;
  float rainEstimateMm = NAN;
  float dailyRainMm = 0.0f;
  bool tofReady = false;
  bool loadCellReady = false;
  bool sdReady = false;
  String timestamp;
  uint32_t updatedAt = 0;
} readings;

String jsonNumber(float value, uint8_t decimals = 2) {
  return isfinite(value) ? String(value, static_cast<unsigned int>(decimals))
                         : String("null");
}

bool developerAuthenticated() {
  if (developerSessionToken.length() == 0 || millis() - developerSessionCreatedMs > 3600000UL) {
    developerSessionToken = "";
    return false;
  }
  const String cookies = server.header("Cookie");
  const String key = "dev_session=";
  const int start = cookies.indexOf(key);
  if (start < 0) return false;
  const int valueStart = start + key.length();
  int valueEnd = cookies.indexOf(';', valueStart);
  if (valueEnd < 0) valueEnd = cookies.length();
  return cookies.substring(valueStart, valueEnd) == developerSessionToken;
}

void handleDeveloperLogin() {
  if (String(DEV_MODE_PASSWORD) == "CHANGE_THIS_PASSWORD" || String(DEV_MODE_PASSWORD).length() < 8) {
    server.send(503, "text/plain", "Set a private DEV_MODE_PASSWORD of at least 8 characters in wifi_secrets.h, then rebuild.");
    return;
  }
  if (!server.hasArg("password") || server.arg("password") != String(DEV_MODE_PASSWORD)) {
    delay(250);
    server.send(401, "text/plain", "Incorrect password.");
    return;
  }
  char token[33];
  snprintf(token, sizeof(token), "%08lx%08lx%08lx%08lx",
           static_cast<unsigned long>(esp_random()), static_cast<unsigned long>(esp_random()),
           static_cast<unsigned long>(esp_random()), static_cast<unsigned long>(esp_random()));
  developerSessionToken = token;
  developerSessionCreatedMs = millis();
  server.sendHeader("Set-Cookie", "dev_session=" + developerSessionToken + "; HttpOnly; SameSite=Strict; Path=/; Max-Age=3600");
  server.send(200, "text/plain", "Developer sign-in successful.");
}

void handleDeveloperLogout() {
  developerSessionToken = "";
  server.sendHeader("Set-Cookie", "dev_session=; HttpOnly; SameSite=Strict; Path=/; Max-Age=0");
  server.send(200, "text/plain", "Signed out.");
}

void handleRoot() {
  static const char PAGE[] PROGMEM = R"rawliteral(<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><meta name="theme-color" content="#0b1720"><title>Weather Station</title>
<style>
:root{color-scheme:dark;--bg:#0b1720;--panel:#12232e;--panel2:#172b37;--line:#243a47;--muted:#91a6b2;--text:#eef6f7;--teal:#52d6bd;--blue:#7dbaff;--amber:#ffc875;--red:#ff827b}*{box-sizing:border-box}body{margin:0;background:radial-gradient(ellipse at 50% -20%,#1e3b49 0,var(--bg) 58%);color:var(--text);font:15px/1.5 system-ui,-apple-system,Segoe UI,sans-serif;min-height:100vh}.shell{max-width:1120px;margin:auto;padding:32px 24px 48px}.topbar{display:flex;align-items:center;justify-content:space-between;gap:20px;margin-bottom:30px}.brand{display:flex;align-items:center;gap:13px}.logo{width:46px;height:46px;border-radius:15px;background:#183b42;color:var(--teal);display:grid;place-items:center;font-size:24px}.eyebrow{font-size:11px;letter-spacing:.15em;text-transform:uppercase;color:var(--muted);font-weight:700}.brand h1{font-size:19px;margin:1px 0 0;letter-spacing:-.02em}.connection{display:flex;align-items:center;gap:8px;padding:8px 12px;border:1px solid var(--line);border-radius:99px;background:#10212a;color:var(--muted);font-size:12px}.dot{width:8px;height:8px;border-radius:50%;background:var(--amber);box-shadow:0 0 12px currentColor}.connection.online{color:var(--teal)}.connection.online .dot{background:var(--teal)}.hero{display:grid;grid-template-columns:1.5fr 1fr;gap:16px;margin-bottom:25px}.hero-main,.hero-side,.section,.tools{background:linear-gradient(145deg,#142833,#10202a);border:1px solid var(--line);border-radius:21px}.hero-main{padding:27px 30px;position:relative;overflow:hidden}.hero-main:after{content:"";position:absolute;width:220px;height:220px;border-radius:50%;right:-50px;top:-70px;background:radial-gradient(circle,#3aa99424,transparent 70%)}.hero-main .eyebrow{color:var(--teal)}.hero-main h2{font-size:22px;margin:8px 0 18px;letter-spacing:-.03em}.hero-readings{display:flex;align-items:flex-end;gap:28px;flex-wrap:wrap;position:relative;z-index:1}.hero-temp{font-size:clamp(56px,8vw,82px);font-weight:650;line-height:.95;letter-spacing:-.07em}.hero-temp span{font-size:24px;color:var(--muted);letter-spacing:0;vertical-align:top;margin-left:4px}.hero-meta{display:flex;gap:22px;padding-bottom:7px}.hero-meta label{display:block;color:var(--muted);font-size:11px;text-transform:uppercase;letter-spacing:.1em}.hero-meta strong{font-size:18px;font-weight:600}.hero-side{padding:24px;display:flex;flex-direction:column;justify-content:space-between}.clock{font-size:21px;font-weight:600;letter-spacing:.02em}.date{color:var(--muted);font-size:13px;margin-top:3px}.updated{margin-top:24px;color:var(--muted);font-size:12px}.updated b{color:var(--teal);font-weight:500}.section{padding:22px 23px;margin-top:16px}.section-head{display:flex;justify-content:space-between;align-items:center;margin-bottom:15px}.section h3{font-size:14px;margin:0;font-weight:650;letter-spacing:.01em}.section-sub{color:var(--muted);font-size:11px}.badge{display:inline-flex;align-items:center;border:1px solid #70583a;background:#342a1c;color:var(--amber);border-radius:99px;padding:4px 9px;font-size:10px;font-weight:700;letter-spacing:.04em;white-space:nowrap}.grid{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:10px}.card{min-height:91px;background:#0e1d26;border:1px solid #20343f;border-radius:14px;padding:14px 15px;transition:border-color .2s,transform .2s}.card:hover{border-color:#3a6669;transform:translateY(-1px)}.card small{display:block;color:var(--muted);font-size:11px;margin-bottom:8px}.card-foot{display:flex;align-items:center;justify-content:space-between;gap:8px;margin-top:7px}.card-foot .hint{font-size:10px;margin:0;color:#738a96}.reading-status{font-size:9px;text-transform:uppercase;letter-spacing:.05em;color:var(--teal);white-space:nowrap}.reading-status.missing{color:var(--red)}.reading-status.waiting{color:var(--amber)}.v{font-size:19px;font-weight:620;letter-spacing:-.025em;overflow-wrap:anywhere}.section[data-kind="air"] .card:nth-child(-n+3) .v{color:var(--teal)}.section[data-kind="wind"] .v{color:var(--blue)}.section[data-kind="rain"] .v{color:var(--amber)}.section[data-kind="system"] .v{font-size:15px}.tools{padding:18px 21px;margin-top:16px;display:flex;align-items:center;justify-content:space-between;gap:20px;flex-wrap:wrap}.tool-copy h3{font-size:14px;margin:0 0 4px}.tool-copy p{font-size:12px;color:var(--muted);margin:0;max-width:440px}.buttons{display:flex;gap:9px;flex-wrap:wrap}.btn{border:1px solid var(--line);border-radius:11px;background:#172b37;color:var(--text);padding:10px 14px;font:600 12px system-ui;cursor:pointer;transition:.2s}.btn:hover{border-color:#477078;transform:translateY(-1px)}.btn.primary{background:var(--teal);border-color:var(--teal);color:#09211f}.btn.recording{background:#6b292a;border-color:#914846;color:#fff}.statusline{flex-basis:100%;margin-top:-12px;color:var(--muted);font-size:11px}.footer{text-align:center;color:#6d8490;font-size:11px;padding-top:22px}.error{color:var(--red)!important}.mode-actions{display:flex;gap:8px;align-items:center}.mode-actions .btn{padding:8px 11px}.mode-pill{font-size:10px;color:var(--teal);text-transform:uppercase;letter-spacing:.08em}.login-panel{position:fixed;inset:0;background:#061017dc;display:grid;place-items:center;padding:18px;z-index:10}.login-card{width:min(390px,100%);background:#12232e;border:1px solid var(--line);border-radius:19px;padding:25px;box-shadow:0 20px 70px #0008}.login-card h2{margin:0 0 6px;font-size:20px}.login-card p{margin:0 0 18px;color:var(--muted);font-size:13px}.login-card input{width:100%;border:1px solid var(--line);background:#0b1720;border-radius:10px;padding:12px;color:var(--text);font:inherit;margin-bottom:10px}.login-error{min-height:20px;color:var(--red);font-size:12px}.dev-only[hidden],.login-panel[hidden]{display:none!important}@media(max-width:760px){.shell{padding:22px 15px 32px}.hero{grid-template-columns:1fr}.hero-side{min-height:120px}.grid{grid-template-columns:repeat(2,minmax(0,1fr))}.topbar{margin-bottom:20px}}@media(max-width:430px){.hero-main{padding:22px}.hero-meta{gap:14px}.grid{gap:8px}.section{padding:17px 14px}.card{padding:12px;min-height:84px}.v{font-size:17px}.connection{font-size:0}.connection .dot{margin:0}}
.reading-status{min-width:8px}.reading-status:empty:before{content:"";display:block;width:7px;height:7px;border-radius:50%;background:var(--teal);box-shadow:0 0 7px #52d6bd66}.reading-status.missing:empty:before{background:var(--red);box-shadow:0 0 7px #ff827b66}.reading-status.waiting:empty:before{background:var(--amber)}.hero-status{display:inline-block;width:8px;height:8px;border-radius:50%;margin:0 0 8px 4px;vertical-align:middle;background:var(--teal);box-shadow:0 0 7px #52d6bd66}.hero-status.missing{background:var(--red);box-shadow:0 0 7px #ff827b66}@media(max-width:900px){.grid{grid-template-columns:repeat(2,minmax(0,1fr))}}@media(max-width:600px){.topbar{align-items:flex-start;flex-wrap:wrap}.mode-actions{flex-wrap:wrap;justify-content:flex-end}.hero-main{padding:23px}.hero-readings{gap:20px}}@media(max-width:430px){.shell{padding:18px 12px 28px}.brand{gap:9px}.logo{width:40px;height:40px}.mode-actions{gap:6px}.mode-actions .btn{padding:7px 9px;font-size:11px}.mode-pill{font-size:9px}.hero-main{padding:20px}.grid{gap:8px}.section{padding:17px 13px}.card{padding:12px;min-height:84px}.v{font-size:17px}.connection{padding:8px}.connection span{display:none}.connection .dot{margin:0}}@media(max-width:360px){.grid{grid-template-columns:1fr}}.hero{display:block;margin-bottom:0}.outdoor-section{margin-top:0;padding:22px 23px}.outdoor-section .section-head{margin-bottom:17px}.outdoor-layout{display:grid;grid-template-columns:minmax(210px,.8fr) minmax(0,2fr);align-items:stretch;gap:12px}.temperature-tile{display:flex;flex-direction:column;justify-content:center;min-height:135px;padding:16px 20px;border:1px solid #24404a;border-radius:15px;background:radial-gradient(ellipse at 90% 5%,#3aa99420,transparent 60%),#0e1d26}.temperature-reading{display:flex;align-items:flex-end}.temperature-hint{color:var(--muted);font-size:11px;margin-top:12px}.outdoor-grid{grid-template-columns:repeat(3,minmax(0,1fr));align-content:stretch}.outdoor-grid .card{min-height:135px;display:flex;flex-direction:column;justify-content:center}.section-sub b{color:var(--teal);font-weight:500}.header-clock{margin-left:auto;min-width:180px}.header-clock strong{display:block;font-size:17px;line-height:1.35;font-weight:600;white-space:nowrap}.header-clock span{display:block;color:var(--muted);font-size:11px}.mode-actions{margin-left:8px}@media(max-width:900px){.outdoor-layout{grid-template-columns:1fr}.temperature-tile{min-height:110px}.outdoor-grid{grid-template-columns:repeat(3,minmax(0,1fr))}}@media(max-width:760px){.topbar{align-items:center}.header-clock{margin-left:auto}.mode-actions{margin-left:0}.outdoor-section{padding:18px 16px}}@media(max-width:600px){.topbar{align-items:flex-start}.header-clock{order:3;width:100%;margin:0 0 0 49px}.mode-actions{margin-left:auto}.header-clock strong{font-size:15px}.header-clock span{font-size:10px}.outdoor-grid{grid-template-columns:repeat(2,minmax(0,1fr))}}@media(max-width:430px){.outdoor-section{padding:16px 12px}.temperature-tile{padding:15px}.outdoor-grid{gap:7px}.outdoor-grid .card{min-height:110px}}.battery-widget{min-width:104px;padding:7px 10px;border:1px solid var(--line);border-radius:12px;background:#10212a}.battery-label{display:block;color:var(--muted);font-size:9px;letter-spacing:.1em;text-transform:uppercase}.battery-row{display:flex;align-items:center;gap:8px}.battery-row strong{font-size:13px;font-weight:650;min-width:31px}.battery-icon{position:relative;width:31px;height:15px;padding:2px;border:1px solid #8ba5af;border-radius:4px}.battery-icon:after{content:"";position:absolute;right:-4px;top:4px;width:3px;height:5px;border-radius:0 2px 2px 0;background:#8ba5af}.battery-icon span{display:block;height:100%;width:0;border-radius:1px;background:var(--teal);transition:width .25s ease,background .25s ease}.battery-widget.low .battery-icon span{background:var(--amber)}.battery-widget.unavailable .battery-icon{border-color:#7a858b}.battery-widget.unavailable .battery-icon span{background:var(--red)}.battery-widget small{display:block;color:#738a96;font-size:9px;white-space:nowrap}.battery-widget.unavailable small{color:var(--amber)}@media(max-width:600px){.mode-actions{order:1}.battery-widget{order:2;margin-left:auto}.header-clock{order:3;margin:0;width:100%}}@media(max-width:430px){.battery-widget{padding:6px 8px;min-width:94px}.battery-widget small{font-size:8px}.header-clock{margin-left:49px}}.topbar{gap:16px;padding:14px 16px;border:1px solid #243a47;border-radius:20px;background:linear-gradient(110deg,#142833e8,#10202ae8);box-shadow:0 12px 34px #0002}.brand{min-width:230px}.header-clock{margin-left:auto;min-width:210px;padding-left:18px;border-left:1px solid var(--line)}.battery-widget{flex:none}.mode-actions{margin-left:0;gap:9px}.topbar .connection{white-space:nowrap}.underdev-grid{grid-template-columns:repeat(4,minmax(0,1fr))}.underdev-grid .card{min-height:108px;display:flex;flex-direction:column;justify-content:center}.underdev-grid .v{font-size:22px;color:var(--blue)}.underdev-grid .card-foot .hint{color:#91a6b2}.section[data-kind="underdev"]{background:linear-gradient(145deg,#142833,#101f29);border-color:#34434a}.section[data-kind="underdev"] .section-head{align-items:flex-start}@media(max-width:1000px){.topbar{flex-wrap:wrap}.brand{flex:1}.header-clock{margin-left:0}.mode-actions{margin-left:auto}}@media(max-width:760px){.topbar{padding:13px}.brand{min-width:0}.header-clock{border-left:0;padding-left:0;min-width:0}.mode-actions{margin-left:auto}.underdev-grid{grid-template-columns:repeat(2,minmax(0,1fr))}}@media(max-width:600px){.topbar{align-items:center}.battery-widget{order:initial;margin-left:0}.header-clock{order:initial;width:auto;margin:0}.mode-actions{order:initial;margin-left:auto}.underdev-grid .card{min-height:96px}}@media(max-width:430px){.topbar{gap:10px}.brand{flex-basis:calc(100% - 120px)}.header-clock{order:3;flex:1}.battery-widget{order:4;margin-left:auto}.mode-actions{order:5;flex-basis:100%;justify-content:flex-end}.underdev-grid{gap:8px}}</style></head><body><main class="shell">
<header class="topbar"><div class="brand"><div class="logo">⌁</div><div><div class="eyebrow">Live monitoring</div><h1>Weather Station</h1></div></div><div class="header-clock"><div class="eyebrow">Station time</div><strong id="headerClock">Waiting for RTC…</strong><span id="headerDate">Local station time</span></div><div class="battery-widget" id="batteryWidget" title="Battery percentage is estimated from pack voltage"><span class="battery-label">Battery</span><div class="battery-row"><div class="battery-icon" id="batteryProgress" role="progressbar" aria-label="Estimated battery percentage" aria-valuemin="0" aria-valuemax="100"><span id="batteryFill"></span></div><strong id="batteryPercent">--%</strong></div><small id="batteryHint">Checking voltage</small></div><div class="mode-actions"><span class="mode-pill" id="modeLabel">User view</span><button class="btn" id="modeButton" onclick="openLogin()">Developer sign in</button><button class="btn dev-only" id="logoutButton" onclick="logout()" hidden>Sign out</button><div class="connection" id="connection"><i class="dot"></i><span id="connText">Connecting</span></div></div></header>
<section class="section outdoor-section" data-kind="air"><div class="section-head"><h3>Outdoor conditions</h3></div><div class="outdoor-layout"><div class="temperature-tile"><div class="eyebrow">Temperature</div><div class="temperature-reading"><div class="hero-temp" id="heroTemp">--<span>°C</span></div><i class="hero-status missing" id="heroTempStatus" title="Waiting for sensor" aria-label="Temperature sensor status"></i></div><div class="temperature-hint">Current outdoor temperature</div></div><div class="grid outdoor-grid" id="outdoorCards"></div></div></section>
<div id="sections"></div>
<section class="tools dev-only" id="devTools" hidden><div class="tool-copy"><h3>Developer tools</h3><p>Record full sensor readings or test the servo motor. Keep the drain linkage clear before starting.</p></div><div class="buttons"><button class="btn primary" id="recordButton" onclick="toggleRecording()">Start CSV recording</button><button class="btn" onclick="testServo()">Test servo motor</button></div><div class="statusline" id="updated">Latest sample: waiting…</div><div class="statusline" id="recordStatus">Recording is off.</div><div class="statusline" id="servoStatus">Servo stays still until you request a test.</div></section>
<div class="login-panel" id="loginPanel" hidden><form class="login-card" onsubmit="login(event)"><h2>Developer sign in</h2><p>Unlock detailed Wind and Rainfall readings, sensor diagnostics, CSV recording, and the servo test.</p><input id="devPassword" type="password" autocomplete="current-password" placeholder="Developer password" required><div class="login-error" id="loginError"></div><div class="buttons"><button class="btn primary" type="submit">Sign in</button><button class="btn" type="button" onclick="closeLogin()">Cancel</button></div></form></div>
<div class="footer">Weather Station · Sensor data refreshes every 2 seconds</div></main>
<script>
const groups=[{title:'Air & environment',kind:'air',fields:[['Humidity','humidity_pct',' %'],['Pressure','pressure_hPa',' hPa'],['VOC index','voc_index','']]},{title:'Light & station health',kind:'system',fields:[['Light sensor · raw ADC','light_adc',''],['Estimated UV index','uv_index',''],['SD card','sd_ready','']]},{title:'Wind & Rainfall',kind:'underdev',fields:[['Hall sensor','wind_kmh',' km/h'],['LM393 rain detector','raining',''],['Daily gauge total','daily_rain_mm',' mm']]},{title:'Wind',kind:'wind',fields:[['Hall sensor','wind_kmh',' km/h'],['MT6701','wind_dir_deg',' °']]},{title:'Rainfall',kind:'rain',fields:[['LM393 rain detector','raining',''],['HX711 load cell','rain_mass_g',' g'],['VL53L0X ToF','tof_distance_mm',' mm'],['VL53L0X ToF','rain_level_mm',' mm'],['HX711 load cell','rain_mass_mm',' mm'],['Rain gauge estimate','rain_estimate_mm',' mm'],['Daily gauge total','daily_rain_mm',' mm']]}];
const csvKeys=['timestamp','updated_ms','temp_C','humidity_pct','pressure_hPa','voc_index','light_adc','uv_index','battery_V','wind_kmh','wind_dir_deg','raining','rain_mass_g','tof_distance_mm','rain_level_mm','rain_mass_mm','rain_estimate_mm','daily_rain_mm','sd_ready'];const csvHeaders=['RTC time','Sample millis','Temperature C','Humidity percent','Pressure hPa','VOC index','Light ADC','UV index','Battery V','Wind kmh','Wind direction degrees','Raining','Rain mass g','ToF distance mm','Rain depth ToF mm','Rain depth scale mm','Rain estimate mm','Daily rain mm','SD card ready'];let recording=false,recordRows=[],lastRecordedMillis=null;
const hints={humidity_pct:'Relative humidity',pressure_hPa:'Hectopascals',voc_index:'Relative scale · higher means more VOCs',light_adc:'Raw sensor value · 0–4095',uv_index:'Approximate UV index',battery_V:'Volts',wind_kmh:'Kilometres per hour',wind_dir_deg:'Degrees · 0–360',raining:'Rain detected / clear',rain_mass_g:'Grams',tof_distance_mm:'Millimetres',rain_level_mm:'Millimetres',rain_mass_mm:'Millimetres',rain_estimate_mm:'Millimetres',daily_rain_mm:'Millimetres today',sd_ready:'MicroSD status'};
let lastSampleMillis=null,lastSampleSeenAt=0,displayedBatteryPercent=-1;
function renderFreshness(){const el=document.getElementById('updated');if(!el)return;if(!lastSampleSeenAt){el.textContent='Latest sample: waiting…';return}const age=Math.max(0,Math.floor((Date.now()-lastSampleSeenAt)/1000));el.textContent='Latest sample: '+(age<2?'Just now':age+' sec ago');el.classList.toggle('error',age>5)}
function formatStationTime(value){const m=String(value||'').match(/^(\d{4})-(\d{2})-(\d{2})T(\d{2}):(\d{2}):(\d{2})/);if(!m)return{time:value||'RTC unavailable',date:'Local station time'};const hour=Number(m[4]),ampm=hour>=12?'PM':'AM',hour12=hour%12||12;const date=new Date(Number(m[1]),Number(m[2])-1,Number(m[3]));return{time:`${hour12}:${m[5]}:${m[6]} ${ampm}`,date:date.toLocaleDateString(undefined,{weekday:'long',month:'short',day:'numeric',year:'numeric'})+' · Local station time'}}
function updateBattery(voltage){const percentEl=document.getElementById('batteryPercent'),fill=document.getElementById('batteryFill'),hint=document.getElementById('batteryHint'),widget=document.getElementById('batteryWidget'),progress=document.getElementById('batteryProgress');const v=Number(voltage);if(!Number.isFinite(v)||v<3.0||v>4.25){percentEl.textContent='--%';fill.style.width='0%';widget.classList.add('unavailable');widget.classList.remove('low','critical');progress.removeAttribute('aria-valuenow');progress.setAttribute('aria-valuetext','Battery reading unavailable');displayedBatteryPercent=-1;hint.textContent='';widget.title=Number.isFinite(v)?`Battery monitor reports ${v.toFixed(2)} V; expected 3.0–4.2 V`:'Battery voltage unavailable';return}const percent=Math.round(Math.max(0,Math.min(100,(v-3.0)/1.2*100)));if(displayedBatteryPercent<0)displayedBatteryPercent=Math.round(percent/2)*2;else if(Math.abs(percent-displayedBatteryPercent)>=2)displayedBatteryPercent=Math.round(percent/2)*2;const shownPercent=displayedBatteryPercent;percentEl.textContent=shownPercent+'%';fill.style.width=shownPercent+'%';progress.setAttribute('aria-valuenow',String(shownPercent));progress.setAttribute('aria-valuetext',shownPercent+' percent estimated');widget.classList.remove('unavailable');widget.classList.toggle('low',shownPercent<=20);widget.classList.toggle('critical',shownPercent<=10);hint.textContent='Estimated from voltage';widget.title=`Estimated charge · ${v.toFixed(2)} V · based on a 3.0–4.2 V Li-ion pack`}
function cardHtml([n,k,u]){return `<div class="card"><small>${n}</small><div class="v" id="v-${k}">—</div><div class="card-foot"><small class="hint">${hints[k]||''}</small><span class="reading-status waiting" id="s-${k}">Checking</span></div></div>`}
document.getElementById('outdoorCards').innerHTML=groups[0].fields.map(cardHtml).join('');
document.getElementById('sections').innerHTML=groups.filter(g=>g.kind!=='air').map(g=>`<section class="section ${g.kind==='wind'||g.kind==='rain'?'dev-only':''}" data-kind="${g.kind}" ${g.kind==='wind'||g.kind==='rain'?'hidden':''}><div class="section-head"><h3>${g.title}</h3>${g.kind==='wind'||g.kind==='rain'||g.kind==='underdev'?'<span class="badge">In development</span>':'<span class="section-sub">Sensor readings</span>'}</div><div class="grid ${g.kind==='underdev'?'underdev-grid':''}">${g.fields.map(cardHtml).join('')}</div></section>`).join('');
let developerMode=false;
function setMode(dev){developerMode=dev;document.getElementById('modeLabel').textContent=dev?'Developer view':'User view';document.getElementById('modeButton').hidden=dev;document.getElementById('logoutButton').hidden=!dev;document.getElementById('devTools').hidden=!dev;document.querySelectorAll('.section[data-kind="wind"],.section[data-kind="rain"]').forEach(el=>el.hidden=!dev);refresh()}
function openLogin(){document.getElementById('loginError').textContent='';document.getElementById('devPassword').value='';document.getElementById('loginPanel').hidden=false;document.getElementById('devPassword').focus()}
function closeLogin(){document.getElementById('loginPanel').hidden=true}
async function login(event){event.preventDefault();const password=document.getElementById('devPassword').value;try{const r=await fetch('/api/login',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams({password})});if(!r.ok)throw Error(await r.text());closeLogin();setMode(true)}catch(e){document.getElementById('loginError').textContent=String(e.message||'Sign in failed.')}}
async function logout(){await fetch('/api/logout',{method:'POST'});setMode(false)}
function fmt(k,v,u){if(k==='raining')return v?'Rain':'No rain';if(v===null||v===undefined){if(k==='wind_kmh'||k==='wind_dir_deg'||k==='daily_rain_mm')v=0;else return 'Unavailable';}if(k==='sd_ready')return v?'Ready':'Not ready';return v+u}function csvCell(v){if(v===null||v===undefined)return '';const s=typeof v==='boolean'?(v?'Yes':'No'):String(v);return '"'+s.replace(/"/g,'""')+'"'}function toggleRecording(){if(!recording){recordRows=[];lastRecordedMillis=null;recording=true;const b=document.getElementById('recordButton');b.textContent='Stop & download CSV';b.classList.add('recording');document.getElementById('recordStatus').textContent='Recording live samples. Keep this page open.';return}recording=false;const b=document.getElementById('recordButton');b.textContent='Start CSV recording';b.classList.remove('recording');if(recordRows.length===0){document.getElementById('recordStatus').textContent='No samples recorded.';return}const csv='\ufeff'+[csvHeaders.map(csvCell).join(','),...recordRows.map(row=>row.map(csvCell).join(','))].join('\r\n');const blob=new Blob([csv],{type:'text/csv;charset=utf-8'});const url=URL.createObjectURL(blob);const a=document.createElement('a');a.href=url;a.download='weather_station_'+new Date().toISOString().replace(/[:.]/g,'-')+'.csv';a.click();setTimeout(()=>URL.revokeObjectURL(url),1000);document.getElementById('recordStatus').textContent='Downloaded '+recordRows.length+' rows. Open the CSV in Excel.'}
function setReading(k,d){const valueEl=document.getElementById('v-'+k),statusEl=document.getElementById('s-'+k);let v=d[k];if((k==='wind_kmh'||k==='wind_dir_deg'||k==='daily_rain_mm')&&(v===null||v===undefined||!Number.isFinite(Number(v))))v=0;valueEl.textContent=fmt(k,v,groups.flatMap(g=>g.fields).find(f=>f[1]===k)?.[2]||'');let ready=null;if(k==='humidity_pct')ready=d.aht_ready;else if(k==='pressure_hPa')ready=d.bmp_ready;else if(k==='voc_index')ready=d.sgp_ready;else if(k==='rain_mass_g'||k==='rain_mass_mm')ready=d.load_cell_ready;else if(k==='tof_distance_mm'||k==='rain_level_mm')ready=d.tof_ready;else if(k==='wind_dir_deg')ready=d.mt6701_ready;else if(k==='raining')ready=d.rain_detector_ready;else if(k==='sd_ready')ready=d.sd_ready;const missing=v===null||v===undefined||ready===false;statusEl.textContent=missing?(ready===false?'Not detected':'No reading'):'';statusEl.title=missing?(ready===false?'Sensor not detected':'No reading received'):'Reading available';statusEl.setAttribute('aria-label',statusEl.title);statusEl.classList.toggle('missing',missing);statusEl.classList.remove('waiting')}
async function refresh(){try{const r=await fetch(developerMode?'/api/dev/readings':'/api/readings');if(!r.ok){if(r.status===401&&developerMode){setMode(false);return}throw Error()}const d=await r.json();document.getElementById('connection').classList.add('online');document.getElementById('connText').textContent='Station online';document.getElementById('heroTemp').innerHTML=d.temp_C===null?'--<span>°C</span>':Number(d.temp_C).toFixed(1)+'<span>°C</span>';const tempOk=d.aht_ready&&d.temp_C!==null;document.getElementById('heroTempStatus').classList.toggle('missing',!tempOk);document.getElementById('heroTempStatus').title=tempOk?'Temperature sensor reading available':'Temperature sensor not detected';document.getElementById('heroTempStatus').setAttribute('aria-label',document.getElementById('heroTempStatus').title);updateBattery(d.battery_V);const stationTime=formatStationTime(d.timestamp);document.getElementById('headerClock').textContent=stationTime.time;document.getElementById('headerDate').textContent=stationTime.date;if(d.updated_ms!==lastSampleMillis){lastSampleMillis=d.updated_ms;lastSampleSeenAt=Date.now()}if(developerMode)renderFreshness();for(const g of groups)if(developerMode||!['wind','rain'].includes(g.kind))for(const [n,k] of g.fields)setReading(k,d);if(recording&&d.updated_ms!==lastRecordedMillis){recordRows.push(csvKeys.map(k=>d[k]));lastRecordedMillis=d.updated_ms;document.getElementById('recordStatus').textContent='Recording '+recordRows.length+' rows…'}}catch(e){document.getElementById('connection').classList.remove('online');document.getElementById('connText').textContent='Station offline';if(developerMode){document.getElementById('updated').textContent='No connection';document.getElementById('updated').classList.add('error')}}}async function testServo(){if(!confirm('Keep the drain linkage clear. Move servo through 0, 45, 90, then 0 degrees?'))return;document.getElementById('servoStatus').textContent='Servo test running…';try{const r=await fetch('/api/test/servo',{method:'POST'});document.getElementById('servoStatus').textContent=await r.text()}catch(e){document.getElementById('servoStatus').textContent='Servo test request failed.'}}refresh();setInterval(refresh,2000);setInterval(renderFreshness,1000);
</script></body></html>)rawliteral";
  server.send_P(200, "text/html", PAGE);
}

String publicReadingsJson() {
  String body = "{";
  body += "\"temp_C\":" + jsonNumber(readings.temp);
  body += ",\"humidity_pct\":" + jsonNumber(readings.humidity, 1);
  body += ",\"pressure_hPa\":" + jsonNumber(readings.pressure);
  body += ",\"voc_index\":" + String(readings.voc);
  body += ",\"light_adc\":" + String(readings.light);
  body += ",\"uv_index\":" + jsonNumber(readings.uv);
  body += ",\"battery_V\":" + jsonNumber(readings.battery);
  body += ",\"aht_ready\":" + String(envAhtReady() ? "true" : "false");
  body += ",\"bmp_ready\":" + String(envBmpReady() ? "true" : "false");
  body += ",\"sgp_ready\":" + String(envSgpReady() ? "true" : "false");
  body += ",\"sd_ready\":" + String(readings.sdReady ? "true" : "false");
  // Publish only the four summary readings shown on the public dashboard.
  body += ",\"wind_kmh\":" + jsonNumber(readings.windSpeed);
  body += ",\"wind_dir_deg\":" + jsonNumber(readings.windDirection, 1);
  body += ",\"mt6701_ready\":" + String(isfinite(readings.windDirection) ? "true" : "false");
  body += ",\"raining\":" + String(readings.raining ? "true" : "false");
  body += ",\"rain_detector_ready\":true";
  body += ",\"daily_rain_mm\":" + jsonNumber(readings.dailyRainMm);
  body += ",\"timestamp\":\"" + readings.timestamp + "\"";
  body += ",\"updated_ms\":" + String(readings.updatedAt) + "}";
  return body;
}

String developerReadingsJson() {
  String body = "{";
  body += "\"temp_C\":" + jsonNumber(readings.temp);
  body += ",\"humidity_pct\":" + jsonNumber(readings.humidity, 1);
  body += ",\"pressure_hPa\":" + jsonNumber(readings.pressure);
  body += ",\"voc_index\":" + String(readings.voc);
  body += ",\"light_adc\":" + String(readings.light);
  body += ",\"uv_index\":" + jsonNumber(readings.uv);
  body += ",\"battery_V\":" + jsonNumber(readings.battery);
  body += ",\"wind_kmh\":" + jsonNumber(readings.windSpeed);
  body += ",\"wind_dir_deg\":" + jsonNumber(readings.windDirection, 1);
  body += ",\"mt6701_ready\":" + String(!isnan(readings.windDirection) ? "true" : "false");
  body += ",\"raining\":" + String(readings.raining ? "true" : "false");
  body += ",\"rain_mass_g\":" + jsonNumber(readings.rainMass);
  body += ",\"tof_distance_mm\":" + String(readings.tofDistanceMm < 0 ? String("null") : String(readings.tofDistanceMm));
  body += ",\"rain_level_mm\":" + jsonNumber(readings.rainLevelMm);
  body += ",\"rain_mass_mm\":" + jsonNumber(readings.rainMassMm);
  body += ",\"rain_estimate_mm\":" + jsonNumber(readings.rainEstimateMm);
  body += ",\"daily_rain_mm\":" + jsonNumber(readings.dailyRainMm);
  body += ",\"rain_detector_ready\":true";
  body += ",\"aht_ready\":" + String(envAhtReady() ? "true" : "false");
  body += ",\"bmp_ready\":" + String(envBmpReady() ? "true" : "false");
  body += ",\"sgp_ready\":" + String(envSgpReady() ? "true" : "false");
  body += ",\"tof_ready\":" + String(readings.tofReady ? "true" : "false");
  body += ",\"load_cell_ready\":" + String(readings.loadCellReady ? "true" : "false");
  body += ",\"timestamp\":\"" + readings.timestamp + "\"";
  body += ",\"sd_ready\":" + String(readings.sdReady ? "true" : "false");
  body += ",\"updated_ms\":" + String(readings.updatedAt) + "}";
  return body;
}

void handlePublicReadings() {
  server.send(200, "application/json", publicReadingsJson());
}

void handleDeveloperReadings() {
  if (!developerAuthenticated()) {
    server.send(401, "text/plain", "Developer sign-in required.");
    return;
  }
  server.send(200, "application/json", developerReadingsJson());
}

void handleServoTest() {
  if (!developerAuthenticated()) {
    server.send(401, "text/plain", "Developer sign-in required.");
    return;
  }
  server.send(202, "text/plain", "Servo sweep started. It will return to 0 degrees.");
  testServoOnce();
}

void beginWebServer() {
  const char *headerKeys[] = {"Cookie"};
  server.collectHeaders(headerKeys, 1);
  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/readings", HTTP_GET, handlePublicReadings);
  server.on("/api/dev/readings", HTTP_GET, handleDeveloperReadings);
  server.on("/api/login", HTTP_POST, handleDeveloperLogin);
  server.on("/api/logout", HTTP_POST, handleDeveloperLogout);
  server.on("/api/test/servo", HTTP_POST, handleServoTest);
  server.begin();
  webServerStarted = true;
  Serial.print("Wi-Fi connected. Open http://");
  Serial.println(WiFi.localIP());
  Serial.print("JSON readings: http://");
  Serial.print(WiFi.localIP());
  Serial.println("/api/readings");
}

void beginOta() {
  ArduinoOTA.setHostname("weather-station");
  ArduinoOTA.onStart([]() { Serial.println("OTA update started"); });
  ArduinoOTA.onEnd([]() { Serial.println("OTA update finished; restarting"); });
  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    const unsigned int percent = total == 0 ? 0 : (progress * 100U) / total;
    Serial.printf("OTA progress: %u%%\r", percent);
  });
  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("OTA error: %u\n", static_cast<unsigned int>(error));
  });
  ArduinoOTA.begin();
  otaStarted = true;
  Serial.println("OTA ready (hostname: weather-station)");
}

void refreshDailyRain(const RainTestReadings &rain) {
  const uint32_t dateKey = stationDateKey();
  if (dateKey != 0 && dateKey != lastRainDateKey) {
    dailyRainMm = 0.0f;
    lastRainDateKey = dateKey;
    Serial.println("New RTC date; daily rainfall counter reset.");
  }
  if (isfinite(rain.estimatedRainMm)) {
    if (isfinite(previousRainEstimateMm)) {
      const float increase = rain.estimatedRainMm - previousRainEstimateMm;
      if (increase > 0.02f) dailyRainMm += increase;
    }
    previousRainEstimateMm = rain.estimatedRainMm;
  }
}

String csvNumber(float value, uint8_t decimals = 2) {
  return isfinite(value) ? String(value, static_cast<unsigned int>(decimals))
                         : String();
}

void logSampleToSd() {
  const uint32_t now = millis();
  if (now - lastLogMs < 60000UL) return;
  lastLogMs = now;
  String row = readings.timestamp + "," + csvNumber(readings.temp) + "," +
      csvNumber(readings.humidity, 1) + "," + csvNumber(readings.pressure) +
      "," + String(readings.voc) + "," + String(readings.light) + "," +
      csvNumber(readings.uv) + "," + csvNumber(readings.battery) + "," +
      csvNumber(readings.windSpeed) + "," + csvNumber(readings.windDirection, 1) +
      "," + String(readings.raining ? 1 : 0) + "," + csvNumber(readings.rainMass) +
      "," + String(readings.tofDistanceMm) + "," + csvNumber(readings.rainLevelMm) +
      "," + csvNumber(readings.rainMassMm) + "," + csvNumber(readings.rainEstimateMm) +
      "," + csvNumber(readings.dailyRainMm);
  if (appendCsvRow(row)) Serial.println("SD: appended /weather_log.csv");
}

void maintainWiFi() {
  if (WiFi.status() == WL_CONNECTED) {
    if (!webServerStarted) beginWebServer();
    if (!otaStarted) beginOta();
    if (rtcIsReady() && !ntpSynced &&
        (lastNtpAttemptMs == 0 || millis() - lastNtpAttemptMs >= 300000UL)) {
      lastNtpAttemptMs = millis();
      ntpSynced = syncRtcFromNtp();
    }
    return;
  }
  webServerStarted = false;
  otaStarted = false;
  const uint32_t now = millis();
  if (now - lastWiFiAttemptMs >= 15000UL || lastWiFiAttemptMs == 0) {
    lastWiFiAttemptMs = now;
    Serial.printf("Wi-Fi not connected (status=%d); retrying SSID '%s'\n",
                  static_cast<int>(WiFi.status()), WIFI_SSID);
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
}

void updateStatusLed() {
  const uint32_t now = millis();
  if (statusLedOn) {
    if (now - statusLedTurnedOnMs >= STATUS_LED_PULSE_MS) {
      digitalWrite(STATUS_LED_PIN, LOW);
      statusLedOn = false;
    }
  } else if (now - statusLedLastPulseMs >= STATUS_LED_PERIOD_MS) {
    digitalWrite(STATUS_LED_PIN, HIGH);
    statusLedOn = true;
    statusLedLastPulseMs = now;
    statusLedTurnedOnMs = now;
  }
}
} // namespace

static void scanI2CBus(TwoWire &bus, const char *label) {
  Serial.printf("\nI2C scan (%s):\n", label);
  uint8_t found = 0;
  for (uint8_t address = 1; address < 127; ++address) {
    bus.beginTransmission(address);
    if (bus.endTransmission() == 0) {
      Serial.printf("  Found device at 0x%02X\n", address);
      ++found;
    }
  }
  if (found == 0) {
    Serial.println("  No I2C devices found");
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(STATUS_LED_PIN, OUTPUT);
  digitalWrite(STATUS_LED_PIN, LOW);
  statusLedLastPulseMs = millis() - STATUS_LED_PERIOD_MS;
  delay(500);
  Serial.println("\nWeather Station Sensor Wiring Test");
  Serial.printf("ESP32 reset reason code: %d\n",
                static_cast<int>(esp_reset_reason()));
  Serial.println("Optional WU uploads; servo moves only on manual test command.");

  WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info) {
    if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
      Serial.printf("Wi-Fi disconnected; reason code: %u\n",
                    static_cast<unsigned int>(info.wifi_sta_disconnected.reason));
    }
  });
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  lastWiFiAttemptMs = millis();
  Serial.printf("Connecting to Wi-Fi: %s\n", WIFI_SSID);

  // Sensor modules stay on the default I2C bus (GPIO 21/22).
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(400000); // Match the working MT6701 test sketch; LCD is on a separate bus.
  scanI2CBus(Wire, "sensors: SDA 21, SCL 22");

  setupDisplay(); // LCD uses its separate I2C controller on configured LCD pins.
  setupEnvSensors();
  setupWindSensors();
  setupRainSensors();
  setupStationIo(); // DS3231, MicroSD CSV logger; servo is not moved at boot.
  firebaseSyncBegin();
  Serial.println("Send 's' in Serial Monitor to test the drain servo once.");
  if (weatherUndergroundConfigured()) {
    Serial.println("Weather Underground uploads enabled (once per minute).");
  } else {
    Serial.println("WU upload disabled until station ID/key are set in wifi_secrets.h.");
  }

  Serial.println("\nSensor test running at 1 sample per second.");
  Serial.println("Turn the anemometer by hand and test the rain sensor plate.");
}

void loop() {
  updateStatusLed();

  float temp, humidity, pressure, battery, uv;
  uint16_t voc;
  int light;
  readEnvSensors(temp, humidity, pressure, voc, light, uv, battery);

  float windSpeed, windDirection;
  readWindSensors(windSpeed, windDirection);

  RainTestReadings rain;
  readRainSensors(rain);
  refreshDailyRain(rain);

  readings.temp = temp;
  readings.humidity = humidity;
  readings.pressure = pressure;
  readings.voc = voc;
  readings.light = light;
  readings.uv = uv;
  readings.battery = battery;
  readings.windSpeed = windSpeed;
  readings.windDirection = windDirection;
  readings.raining = rain.raining;
  readings.rainMass = rain.massGrams;
  readings.tofDistanceMm = rain.distanceMm;
  readings.rainLevelMm = rain.levelRainMm;
  readings.rainMassMm = rain.massRainMm;
  readings.rainEstimateMm = rain.estimatedRainMm;
  readings.dailyRainMm = dailyRainMm;
  readings.tofReady = rain.tofReady;
  readings.loadCellReady = rain.scaleReady;
  readings.sdReady = sdCardIsReady();
  readings.timestamp = stationTimestamp();
  readings.updatedAt = millis();

  firebaseSyncPublish(publicReadingsJson(), developerReadingsJson());

  Serial.printf(
      "DATA,%lu,temp_C=%.2f,humidity_pct=%.1f,pressure_hPa=%.2f,voc_index=%u,"
      "light_adc=%d,uv_index=%.2f,battery_V=%.2f,wind_kmh=%.2f,"
      "wind_dir_deg=%.1f,raining=%d,rain_mass_g=%.2f,tof_distance_mm=%d,"
      "rain_level_mm=%.2f,rain_mass_mm=%.2f,rain_estimate_mm=%.2f,"
      "daily_rain_mm=%.2f,rtc=%s,sd=%d\n",
      millis(), temp, humidity, pressure, voc, light, uv, battery, windSpeed,
      windDirection, rain.raining ? 1 : 0, rain.massGrams, rain.distanceMm,
      rain.levelRainMm, rain.massRainMm, rain.estimatedRainMm, dailyRainMm,
      readings.timestamp.c_str(), readings.sdReady ? 1 : 0);

  logSampleToSd();
  if (WiFi.status() == WL_CONNECTED &&
      millis() - lastWuUploadMs >= 60000UL && weatherUndergroundConfigured()) {
    lastWuUploadMs = millis();
    uploadToWeatherUnderground(temp, humidity, pressure, windSpeed,
                               windDirection, dailyRainMm, uv);
  }

  // Refresh the LCD; its four information pages rotate every three seconds.
  updateEnvDisplay(temp, humidity, pressure, voc, windSpeed, rain.raining,
                   dailyRainMm, battery);
  maintainWiFi();
  if (webServerStarted) server.handleClient();
  if (otaStarted) ArduinoOTA.handle();
  if (firebaseSyncTakeServoTest()) {
    testServoOnce();
    firebaseSyncCompleteServoTest();
  }
  while (Serial.available() > 0) {
    const char command = static_cast<char>(Serial.read());
    if (command == 's' || command == 'S') testServoOnce();
  }
  updateStatusLed();
  const uint32_t waitStartedMs = millis();
  while (millis() - waitStartedMs < 1000UL) {
    updateStatusLed();
    maintainWiFi();
    if (webServerStarted) server.handleClient();
    if (otaStarted) ArduinoOTA.handle();
    if (firebaseSyncTakeServoTest()) {
      testServoOnce();
      firebaseSyncCompleteServoTest();
    }
    while (Serial.available() > 0) {
      const char command = static_cast<char>(Serial.read());
      if (command == 's' || command == 'S') testServoOnce();
    }
    delay(5);
  }
}
