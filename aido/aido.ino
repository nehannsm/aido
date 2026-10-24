/**********************************************************
 *  ESP32 MedBot
 *  - WiFi Access Point + Web UI
 *  - Manual arrow control / Line follower mode (dropdown)
 *  - Mode + status shown on 0.96" SSD1306 OLED
 *  - Medicine schedule page (day + time)
 *  - Release Medicine button -> servo rotates +15 deg
 *
 *  - Vitals page: heart rate / SpO2 / temperature from a MAX30102
 *
 *  Libraries needed (Library Manager):
 *    Adafruit GFX, Adafruit SSD1306, ESP32Servo,
 *    "SparkFun MAX3010x Pulse and Proximity Sensor Library"
 *
 *  Connect to WiFi:  MedBot / 12345678
 *  Open browser:     http://192.168.4.1
 **********************************************************/

#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP32Servo.h>
#include "MAX30105.h"          // SparkFun MAX3010x lib - also drives the MAX30102
#include "spo2_algorithm.h"
#include "heartRate.h"

//================ OLED =================
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

//================ MOTOR PINS =================
// Cytron MDD10A, sign-magnitude mode (PWM = speed, DIR = direction).
// Same pinout as the bare Cytron test sketch that is confirmed working:
//   MDD10A pin 1 GND  -> ESP32 GND   <-- must be a solid, direct wire
//   MDD10A pin 2 PWM2 -> GPIO 27
//   MDD10A pin 3 DIR2 -> GPIO 26
//   MDD10A pin 4 PWM1 -> GPIO 25
//   MDD10A pin 5 DIR1 -> GPIO 33
// Both DIR pins HIGH = forward, as proven by the test sketch.
#define PWM_RIGHT 27      // MDD10A channel 2
#define DIR_RIGHT 26
#define PWM_LEFT  25      // MDD10A channel 1
#define DIR_LEFT  33      // same as the working test sketch
const int MOTOR_SPEED = 200;          // 0-255

// Motor PWM runs on its OWN ledc channels/timers so the servo library
// can never steal them (that clash is what makes the motors buzz/shake).
//
// IMPORTANT - ledc channels are paired onto timers:
//   ch 0,1 -> timer 0    ch 2,3 -> timer 1
//   ch 4,5 -> timer 2    ch 6,7 -> timer 3
// Both motors sit on channels 0+1 (timer 0) and share one frequency.
// Timers 1,2,3 are then handed to ESP32Servo, so nothing overlaps.
#define CH_LEFT    0
#define CH_RIGHT   1
// 1 kHz is analogWrite()'s ESP32 default - the exact frequency the bare Cytron
// test sketch runs at, which is known good on this hardware. The MDD10A accepts
// up to 20 kHz, so if the 1 kHz whine bothers you, raise this a step at a time
// (2000, 5000, 10000) and stop at the last value that stays clean.
#define PWM_FREQ   1000
#define PWM_RES    8                  // 8-bit -> 0..255

#if ESP_ARDUINO_VERSION_MAJOR >= 3
  #define MPWM_ATTACH(pin, ch) ledcAttachChannel(pin, PWM_FREQ, PWM_RES, ch)
  #define MPWM_WRITE(pin, ch, duty) ledcWrite(pin, duty)
#else
  #define MPWM_ATTACH(pin, ch) do { ledcSetup(ch, PWM_FREQ, PWM_RES); \
                                    ledcAttachPin(pin, ch); } while (0)
  #define MPWM_WRITE(pin, ch, duty) ledcWrite(ch, duty)
#endif

//================ ULTRASONIC =================
#define TRIG_PIN 19
#define ECHO_PIN 18

//================ IR SENSORS =================
#define IR_LEFT  4
#define IR_RIGHT 5        // GPIO 5 is a strapping pin (SDIO timing) - fine as an
                          // input, but if the board ever refuses to boot, move
                          // this to 18 and re-test

//================ MAX30102 PULSE OXIMETER =================
// Shares the OLED's I2C bus (SDA 21 / SCL 22) - no extra pins needed.
// Sensor I2C address is 0x57, OLED is 0x3C, so they coexist fine.
MAX30105 pox;
bool poxOK = false;

#define SPO2_BUF        100     // algorithm needs 100 samples @ 25 Hz = 4 s
#define FINGER_IR_MIN   5000    // raw IR below this = nothing on the sensor
#define RECALC_EVERY    25      // recompute once per second

uint32_t irBuf[SPO2_BUF], redBuf[SPO2_BUF];
int  bufCount     = 0;          // how much of the buffer is filled
int  newSamples   = 0;          // samples added since the last calculation

long  irRaw    = 0;
bool  fingerOn = false;

int32_t spo2Val = 0;   int8_t spo2Valid = 0;
int32_t hrVal   = 0;   int8_t hrValid   = 0;
float   dieTempC = 0;

unsigned long beatMs     = 0;   // last detected beat, drives the web pulse dot
unsigned long lastTempMs = 0;

//================ SERVO =================
#define SERVO_PIN 23
#define SERVO_STEP 40          // degrees per dispense press
#define SERVO_MAX  180         // wraps back to 0 after this
Servo medServo;
int  servoAngle   = 0;
int  doseCount    = 0;         // how many times it has been dispensed
unsigned long dispenseMs = 0;  // for the OLED "DISPENSED" flash
unsigned long servoBusyMs = 0; // servo is detached once the move finishes
const unsigned long SERVO_MOVE_TIME = 700;   // ms allowed to complete one step

//================ WIFI AP =================
const char* AP_SSID = "MedBot";
const char* AP_PASS = "12345678";      // min 8 chars
WebServer server(80);

//================ STATE =================
enum Mode { MODE_MANUAL = 0, MODE_LINE = 1 };
Mode currentMode = MODE_MANUAL;

enum Act { ACT_STOP, ACT_FWD, ACT_BACK, ACT_LEFT, ACT_RIGHT };
Act currentAct = ACT_STOP;

Act    lastApplied     = ACT_STOP;   // pins are only rewritten when this changes

long   distanceCm      = 999;
bool   obstacle        = false;
char   manualCmd       = 'S';

// Ultrasonic hysteresis: trip at 15 cm, only release above 20 cm.
// Without the gap a reading hovering near 15 makes the robot stutter.
const long OBST_ON_CM  = 15;
const long OBST_OFF_CM = 20;

// Debounced IR line sensors
bool irL = HIGH, irR = HIGH;         // stable values used for steering
bool irLprev = HIGH, irRprev = HIGH; // last raw sample
unsigned long lastIrMs = 0;
unsigned long lastCmdMs   = 0;
// Browser heartbeats every 200 ms while a control is held. If three in a row
// go missing (page closed, WiFi dropped, tab backgrounded) the bot stops.
const unsigned long CMD_TIMEOUT = 600;

unsigned long lastSonarMs = 0;
unsigned long lastOledMs  = 0;
unsigned long lastTickMs  = 0;

//================ CLOCK (set by browser) =================
bool     timeValid = false;
uint8_t  cDay = 0;                 // 0=Sun .. 6=Sat
uint8_t  cH = 0, cM = 0, cS = 0;

//================ SCHEDULE =================
#define MAX_SCHED 10
struct Sched {
  bool    used;
  uint8_t day;   // 0-6 = Sun..Sat, 7 = Every day
  uint8_t hh;
  uint8_t mm;
  int8_t  firedMin;   // last minute it fired, -1 = none
};
Sched schedList[MAX_SCHED];

bool          medAlert     = false;
unsigned long medAlertMs   = 0;
const unsigned long ALERT_HOLD = 60000;   // banner stays 60 s

const char* DAY_NAMES[8] = {"Sun","Mon","Tue","Wed","Thu","Fri","Sat","Every day"};

//==========================================================
//  WEB PAGE
//==========================================================
const char PAGE_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<title>MedBot</title>
<style>
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
body{margin:0;font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;
     background:#0e1116;color:#e6edf3;padding:14px;max-width:460px;margin:0 auto}
h1{font-size:20px;margin:0 0 12px;letter-spacing:.5px}
.tabs{display:flex;gap:8px;margin-bottom:14px}
.tab{flex:1;padding:10px;text-align:center;border-radius:10px;background:#1a2029;
     border:1px solid #263041;cursor:pointer;font-size:14px}
.tab.on{background:#1f6feb;border-color:#1f6feb;color:#fff}
.card{background:#151b23;border:1px solid #232c39;border-radius:14px;padding:14px;margin-bottom:12px}
label{display:block;font-size:12px;color:#8b98a8;margin-bottom:6px;text-transform:uppercase;letter-spacing:.6px}
select,input{width:100%;padding:11px;border-radius:10px;background:#0e1116;color:#e6edf3;
             border:1px solid #2b3543;font-size:15px}
.pad{display:grid;grid-template-columns:repeat(3,1fr);gap:10px;margin-top:4px}
.btn{background:#1a2029;border:1px solid #2b3543;border-radius:14px;color:#e6edf3;
     font-size:26px;padding:20px 0;text-align:center;user-select:none;cursor:pointer;
     touch-action:none}
.btn.hold{background:#1f6feb;border-color:#1f6feb}
.sp{visibility:hidden}
.ind{display:flex;align-items:center;justify-content:center;border-radius:14px;
     background:#0e1116;border:1px dashed #2b3543;color:#5b6674;
     font-size:13px;font-weight:600;letter-spacing:.5px}
.ind.go{color:#58a6ff;border-color:#1f6feb;border-style:solid}
.hint{margin-top:10px;text-align:center;font-size:12px;color:#5b6674}
.vit{display:grid;grid-template-columns:1fr 1fr 1fr;gap:10px}
.v{background:#0e1116;border:1px solid #232c39;border-radius:12px;
   padding:14px 6px;text-align:center}
.v .n{font-size:26px;font-weight:700;color:#e6edf3;line-height:1.1}
.v .u{font-size:11px;color:#8b98a8;margin-top:2px}
.v .k{font-size:11px;color:#5b6674;text-transform:uppercase;letter-spacing:.6px;
      margin-bottom:6px}
.v.dim .n{color:#3d4653}
.hrt{display:inline-block;color:#ff7b72;font-size:15px;margin-left:5px;
     opacity:.25;transition:opacity .1s}
.hrt.on{opacity:1}
.nof{background:#1e2430;border:1px dashed #2b3543;color:#8b98a8;border-radius:10px;
     padding:14px;font-size:14px;text-align:center;margin-bottom:12px}
.big{width:100%;padding:16px;border:0;border-radius:14px;background:#238636;color:#fff;
     font-size:16px;font-weight:600;cursor:pointer}
.big:active,.big.flash{background:#2ea043}
.st{display:flex;justify-content:space-between;font-size:13px;color:#8b98a8;padding:4px 2px}
.st b{color:#e6edf3;font-weight:600}
.row{display:flex;gap:10px}
.row>div{flex:1}
.add{margin-top:12px;width:100%;padding:14px;border:0;border-radius:12px;
     background:#1f6feb;color:#fff;font-size:15px;font-weight:600;cursor:pointer}
.item{display:flex;align-items:center;justify-content:space-between;padding:12px;
      background:#0e1116;border:1px solid #232c39;border-radius:10px;margin-top:8px}
.item .t{font-size:17px;font-weight:600}
.item .d{font-size:12px;color:#8b98a8;margin-top:2px}
.del{background:none;border:1px solid #3d2a2a;color:#ff7b72;border-radius:8px;
     padding:8px 12px;font-size:13px;cursor:pointer}
.empty{color:#5b6674;font-size:14px;text-align:center;padding:18px 0}
.alert{background:#3d2f0e;border:1px solid #9e6a03;color:#f0c674;border-radius:10px;
       padding:10px;font-size:14px;margin-bottom:12px;text-align:center}
/* ---- 10-SMA readout, deviation badge, trend plot, demo ---- */
.sma{display:grid;grid-template-columns:1fr 1fr;gap:10px;margin-top:10px}
.badge{border-radius:10px;padding:11px;font-size:14px;font-weight:700;text-align:center;
       letter-spacing:.4px;margin-top:12px;border:1px solid;transition:background .15s}
.badge .sub{display:block;font-size:11px;font-weight:500;letter-spacing:.3px;
            margin-top:3px;opacity:.75}
.badge.ok  {background:#0f2c17;border-color:#238636;color:#7ee787}
.badge.hi  {background:#3d1418;border-color:#b62324;color:#ff7b72}
.badge.lo  {background:#12283d;border-color:#1f6feb;color:#58a6ff}
.badge.wait{background:#1e2430;border-color:#2b3543;color:#8b98a8}
canvas{width:100%;height:170px;display:block;border-radius:10px;background:#0e1116;
       border:1px solid #232c39;margin-top:10px}
.leg{display:flex;gap:14px;justify-content:center;flex-wrap:wrap;font-size:11px;
     color:#8b98a8;margin-top:8px}
.leg i{display:inline-block;width:14px;height:3px;border-radius:2px;margin-right:5px;
       vertical-align:middle}
.demo{width:100%;padding:13px;border:1px solid #2b3543;border-radius:12px;
      background:#1a2029;color:#e6edf3;font-size:14px;font-weight:600;cursor:pointer;
      margin-top:10px}
.demo.on{background:#9e6a03;border-color:#9e6a03;color:#fff}
.v.hi .n{color:#ff7b72}
.v.lo .n{color:#58a6ff}
.hide{display:none}
</style></head><body>

<h1>MedBot Control</h1>

<div class="tabs">
  <div class="tab on" id="t0" onclick="tab(0)">Control</div>
  <div class="tab"    id="t1" onclick="tab(1)">Medicine</div>
  <div class="tab"    id="t2" onclick="tab(2)">Vitals</div>
</div>

<!-- ================= CONTROL ================= -->
<div id="p0">
  <div class="alert hide" id="obs">Obstacle ahead - forward blocked</div>

  <div class="card">
    <label>Mode</label>
    <select id="mode" onchange="setMode()">
      <option value="0">Manual Control</option>
      <option value="1">Line Follower</option>
    </select>
  </div>

  <div class="card" id="padCard">
    <div class="pad">
      <div class="sp"></div>
      <div class="btn" data-c="F">&#9650;</div>
      <div class="sp"></div>
      <div class="btn" data-c="L">&#9664;</div>
      <div class="ind" id="ind">IDLE</div>
      <div class="btn" data-c="R">&#9654;</div>
      <div class="sp"></div>
      <div class="btn" data-c="B">&#9660;</div>
      <div class="sp"></div>
    </div>
    <div class="hint">Hold to move &middot; release to stop &middot; arrow keys or WASD</div>
  </div>

  <div class="card">
    <label>Dispenser</label>
    <button class="big" id="dsp1" onclick="dispense(this)">Dispense Medicine</button>
  </div>

  <div class="card">
    <div class="st"><span>Mode</span><b id="sMode">-</b></div>
    <div class="st"><span>Action</span><b id="sAct">-</b></div>
    <div class="st"><span>Distance</span><b id="sDist">-</b></div>
    <div class="st"><span>Servo</span><b id="sAng">-</b></div>
  </div>
</div>

<!-- ================= MEDICINE ================= -->
<div id="p1" class="hide">
  <div class="alert hide" id="due">Medicine due now</div>

  <div class="card">
    <label>Dispenser</label>
    <button class="big" id="dsp2" onclick="dispense(this)">Dispense Medicine</button>
    <div class="st" style="margin-top:10px"><span>Servo position</span><b id="sAng2">-</b></div>
    <div class="st"><span>Doses dispensed</span><b id="sCnt">-</b></div>
  </div>

  <div class="card">
    <label>Add to schedule</label>
    <div class="row">
      <div>
        <select id="day">
          <option value="7">Every day</option>
          <option value="0">Sunday</option><option value="1">Monday</option>
          <option value="2">Tuesday</option><option value="3">Wednesday</option>
          <option value="4">Thursday</option><option value="5">Friday</option>
          <option value="6">Saturday</option>
        </select>
      </div>
      <div><input type="time" id="time" value="08:00"></div>
    </div>
    <button class="add" onclick="addS()">Add Time</button>
  </div>

  <div class="card">
    <label>Scheduled doses</label>
    <div id="list"><div class="empty">No doses scheduled yet</div></div>
  </div>
</div>

<!-- ================= VITALS ================= -->
<div id="p2" class="hide">
  <div class="nof hide" id="nofinger">No finger detected &mdash; place fingertip on the sensor</div>
  <div class="nof hide" id="nopox">MAX30102 not detected &mdash; check the I2C wiring</div>

  <div class="card">
    <label>Readings <span class="hrt" id="hrt">&#10084;</span></label>
    <div class="vit">
      <div class="v" id="vHr">  <div class="k">Heart</div><div class="n" id="nHr">--</div><div class="u">bpm</div></div>
      <div class="v" id="vSp">  <div class="k">SpO&#8322;</div><div class="n" id="nSp">--</div><div class="u">%</div></div>
      <div class="v" id="vTmp"> <div class="k">Temp</div><div class="n" id="nTmp">--</div><div class="u">&deg;C</div></div>
    </div>
    <div class="sma">
      <div class="v" id="vHrA"><div class="k">Heart 10-SMA</div><div class="n" id="nHrA">--</div><div class="u">bpm avg of 10</div></div>
      <div class="v" id="vSpA"><div class="k">SpO&#8322; 10-SMA</div><div class="n" id="nSpA">--</div><div class="u">% avg of 10</div></div>
    </div>

    <div class="badge wait" id="bd">COLLECTING READINGS
      <span class="sub" id="bdSub">0 / 10 samples</span></div>

    <div class="st" style="margin-top:12px"><span>Raw IR</span><b id="nIr">-</b></div>
    <div class="hint">Hold still for a few seconds after placing your finger</div>
  </div>

  <div class="card">
    <label>Trend &mdash; heart rate &amp; SpO&#8322;</label>
    <canvas id="chart"></canvas>
    <div class="leg">
      <span><i style="background:#ff7b72"></i>Heart rate</span>
      <span><i style="background:#f0c674"></i>10-SMA</span>
      <span><i style="background:#9e6a03;opacity:.5"></i>&plusmn;10% band</span>
      <span><i style="background:#58a6ff"></i>SpO&#8322;</span>
    </div>
    <button class="demo" id="dbtn" onclick="toggleDemo()">Run Demo (simulate high &amp; low HR)</button>
    <div class="hint">Demo feeds simulated readings so you can see the above / below alerts</div>
  </div>
</div>

<script>
var tabi=0;

function tab(i){
  tabi=i;
  var tabs=[t0,t1,t2], pages=[p0,p1,p2];
  for(var k=0;k<tabs.length;k++){
    tabs[k].className  = 'tab'+(k==i?' on':'');
    pages[k].className = (k==i?'':'hide');
  }
  if(i==1) loadList();
  if(i==2) drawChart();      // canvas has no width while the page is hidden
}

function get(u){ return fetch(u).catch(function(){}); }

/* ---- clock sync from the browser ---- */
function syncTime(){
  var d=new Date();
  get('/settime?d='+d.getDay()+'&h='+d.getHours()+'&m='+d.getMinutes()+'&s='+d.getSeconds());
}

/* ================= DRIVING =================
   Hold-to-move. Every pressed control (button or key) is tracked in `active`.
   The most recent press wins. When `active` empties the bot stops. There is
   no stop button - releasing is the stop.                                  */

var active = [];        // currently held commands, last entry wins
var hb     = null;      // heartbeat so the ESP32 watchdog stays fed
var NAMES  = {F:'FORWARD', B:'REVERSE', L:'LEFT', R:'RIGHT', S:'IDLE'};

function send(c){ get('/cmd?c='+c); }
function curCmd(){ return active.length ? active[active.length-1] : 'S'; }
function locked(){ return mode.value == '1'; }   // line follower owns the motors

function paint(){
  var c = curCmd();
  for(var i=0;i<bs.length;i++){
    var bc = bs[i].getAttribute('data-c');
    if(active.indexOf(bc) >= 0) bs[i].classList.add('hold');
    else                        bs[i].classList.remove('hold');
  }
  ind.textContent = NAMES[c];
  if(c=='S') ind.classList.remove('go'); else ind.classList.add('go');
}

function drive(){
  var c = curCmd();
  send(c);
  if(hb){ clearInterval(hb); hb = null; }
  if(c != 'S') hb = setInterval(function(){ send(curCmd()); }, 200);
}

function press(c){
  if(locked() || active.indexOf(c) >= 0) return;
  active.push(c);
  paint(); drive();
}

function lift(c){
  var i = active.indexOf(c);
  if(i < 0) return;
  active.splice(i,1);
  paint(); drive();
}

function liftAll(){
  if(!active.length) return;
  active = [];
  paint(); drive();
}

/* ---- on-screen buttons (pointer events cover mouse + touch + stylus) ---- */
function bind(el){
  var c = el.getAttribute('data-c');
  el.addEventListener('pointerdown', function(e){
    e.preventDefault();
    if(el.setPointerCapture) el.setPointerCapture(e.pointerId);
    press(c);
  });
  // pointer capture guarantees we hear the release even if the finger
  // slides off the button before lifting
  el.addEventListener('pointerup',           function(){ lift(c); });
  el.addEventListener('pointercancel',       function(){ lift(c); });
  el.addEventListener('lostpointercapture',  function(){ lift(c); });
  el.addEventListener('contextmenu', function(e){ e.preventDefault(); });
}
var bs = document.querySelectorAll('.btn');
for(var i=0;i<bs.length;i++) bind(bs[i]);

/* ---- keyboard ---- */
var KEYS = {ArrowUp:'F', ArrowDown:'B', ArrowLeft:'L', ArrowRight:'R',
            w:'F', s:'B', a:'L', d:'R',
            W:'F', S:'B', A:'L', D:'R'};

document.addEventListener('keydown', function(e){
  var c = KEYS[e.key];
  if(!c) return;
  e.preventDefault();
  if(e.repeat) return;          // OS auto-repeat is not a new press
  press(c);
});
document.addEventListener('keyup', function(e){
  var c = KEYS[e.key];
  if(c) lift(c);
});

/* ---- failsafes: anything that could swallow a release stops the bot ---- */
window.addEventListener('blur', liftAll);
document.addEventListener('visibilitychange', function(){
  if(document.hidden) liftAll();
});

function setMode(){ liftAll(); get('/mode?m='+mode.value); }

/* ---- dispenser: +15 deg every press ---- */
function dispense(b){
  b.disabled = true;
  b.classList.add('flash');
  fetch('/dispense').then(function(){ poll(); }).catch(function(){})
    .then(function(){
      setTimeout(function(){ b.disabled=false; b.classList.remove('flash'); },400);
    });
}

/* ---- schedule ---- */
function addS(){
  var t=time.value; if(!t) return;
  var p=t.split(':');
  get('/add?d='+day.value+'&h='+p[0]+'&m='+p[1]).then(loadList);
}
function delS(i){ get('/del?i='+i).then(loadList); }

function loadList(){
  fetch('/list').then(function(r){return r.json();}).then(function(a){
    if(!a.length){ list.innerHTML='<div class="empty">No doses scheduled yet</div>'; return; }
    var h='';
    for(var i=0;i<a.length;i++){
      h+='<div class="item"><div><div class="t">'+a[i].t+'</div>'+
         '<div class="d">'+a[i].d+'</div></div>'+
         '<button class="del" onclick="delS('+a[i].i+')">Remove</button></div>';
    }
    list.innerHTML=h;
  }).catch(function(){});
}

/* ================= VITALS + 10-SMA =================
   The dashboard keeps the last 10 accepted readings of HR and SpO2 and shows
   their simple moving average. The live HR is then compared against the SMA of
   the ten readings that came BEFORE it - comparing against a window that already
   contains the new value would let a spike hide inside its own average.
   Outside +/-10% of that baseline the reading is flagged HIGH or LOW.          */

var SMA_N   = 10;        // window length
var BAND    = 0.10;      // +/-10% of the SMA counts as normal
var PLOT_MAX= 90;        // points kept on the chart
var MIN_GAP = 900;       // ms - the ESP32 only recomputes ~1x/s, so don't
                         // double-count the same reading on consecutive polls

var hrWin=[], spWin=[];              // last 10 readings (the SMA window)
var hrHist=[], spHist=[], smaHist=[];// plot history (smaHist tracks hrHist)
var lastAddMs = 0;
var hrState   = 'wait';              // wait | ok | hi | lo
var baseSMA   = 0;                   // SMA of the 10 readings before the newest

function push(a,v,cap){ a.push(v); if(a.length>cap) a.shift(); }
function mean(a){ if(!a.length) return 0;
                  var s=0; for(var i=0;i<a.length;i++) s+=a[i]; return s/a.length; }

/* Accept one HR/SpO2 pair into the moving-average window. */
function addReading(hr, sp){
  if(hr > 0){
    // baseline = average of the previous 10, captured before this value lands
    baseSMA = (hrWin.length >= SMA_N) ? mean(hrWin) : 0;
    push(hrWin, hr, SMA_N);
    push(hrHist, hr, PLOT_MAX);
    push(smaHist, mean(hrWin), PLOT_MAX);

    if(hrWin.length < SMA_N || !baseSMA){
      hrState = 'wait';
    } else if(hr > baseSMA*(1+BAND)){
      hrState = 'hi';
    } else if(hr < baseSMA*(1-BAND)){
      hrState = 'lo';
    } else {
      hrState = 'ok';
    }
  }
  if(sp > 0){ push(spWin, sp, SMA_N); push(spHist, sp, PLOT_MAX); }
}

function clearHist(){
  hrWin=[]; spWin=[]; hrHist=[]; spHist=[]; smaHist=[];
  hrState='wait'; baseSMA=0; lastAddMs=0;
}

/* ---- badge + SMA cells ---- */
function paintSMA(){
  var hrA = hrWin.length ? mean(hrWin) : 0;
  var spA = spWin.length ? mean(spWin) : 0;

  nHrA.textContent = hrA ? hrA.toFixed(1) : '--';
  nSpA.textContent = spA ? spA.toFixed(1) : '--';
  vHrA.className = 'v'+(hrA ? '' : ' dim');
  vSpA.className = 'v'+(spA ? '' : ' dim');

  var cur = hrHist.length ? hrHist[hrHist.length-1] : 0;
  bd.className = 'badge '+hrState;

  if(hrState=='wait'){
    bd.innerHTML = 'COLLECTING READINGS<span class="sub">'+
                   hrWin.length+' / '+SMA_N+' samples</span>';
  } else {
    var lo = baseSMA*(1-BAND), hi = baseSMA*(1+BAND);
    var head = hrState=='hi' ? 'HEART RATE ABOVE 10-SMA'
             : hrState=='lo' ? 'HEART RATE BELOW 10-SMA'
             : 'HEART RATE NORMAL';
    var d = baseSMA ? ((cur-baseSMA)/baseSMA*100) : 0;
    bd.innerHTML = head+'<span class="sub">'+cur.toFixed(0)+' bpm vs SMA '+
                   baseSMA.toFixed(1)+' &middot; '+(d>=0?'+':'')+d.toFixed(1)+
                   '% &middot; band '+lo.toFixed(0)+'-'+hi.toFixed(0)+' bpm</span>';
  }
  // tint the live HR cell to match
  if(hrState=='hi' || hrState=='lo') vHr.className = 'v '+hrState;
}

/* ---- canvas trend plot ---- */
function drawChart(){
  var c = chart, ctx = c.getContext('2d');
  var w = c.clientWidth || 300, h = 170;
  var dpr = window.devicePixelRatio || 1;
  if(c.width != Math.round(w*dpr)){ c.width = Math.round(w*dpr); c.height = Math.round(h*dpr); }
  ctx.setTransform(dpr,0,0,dpr,0,0);
  ctx.clearRect(0,0,w,h);

  var L=30, R=w-32, T=12, B=h-18;

  // ---- HR axis: auto-range over the visible data, min 30 bpm tall ----
  var lo=999, hi=0, i;
  for(i=0;i<hrHist.length;i++){ if(hrHist[i]<lo) lo=hrHist[i]; if(hrHist[i]>hi) hi=hrHist[i]; }
  for(i=0;i<smaHist.length;i++){
    var b1=smaHist[i]*(1-BAND), b2=smaHist[i]*(1+BAND);
    if(b1<lo) lo=b1; if(b2>hi) hi=b2;
  }
  if(!hrHist.length){ lo=50; hi=110; }
  if(hi-lo < 30){ var mid=(hi+lo)/2; lo=mid-15; hi=mid+15; }
  lo -= 4; hi += 4;

  function yHR(v){ return B - (v-lo)/(hi-lo)*(B-T); }
  function ySP(v){ return B - (v-85)/(15)*(B-T); }        // SpO2 fixed 85-100%
  function xAt(k,n){ return n<2 ? R : L + k*(R-L)/(n-1); }

  // grid + axis labels
  ctx.font = '9px system-ui,sans-serif';
  ctx.textBaseline = 'middle';
  for(i=0;i<=3;i++){
    var y = T + i*(B-T)/3;
    ctx.strokeStyle = '#1c242f'; ctx.lineWidth = 1;
    ctx.beginPath(); ctx.moveTo(L,y); ctx.lineTo(R,y); ctx.stroke();
    ctx.fillStyle = '#5b6674'; ctx.textAlign = 'right';
    ctx.fillText((hi-(hi-lo)*i/3).toFixed(0), L-4, y);
    ctx.fillStyle = '#3f5570'; ctx.textAlign = 'left';
    ctx.fillText((100-15*i/3).toFixed(0), R+4, y);
  }

  var n = hrHist.length;

  // ---- +/-10% band around the SMA ----
  if(n > 1){
    ctx.beginPath();
    for(i=0;i<n;i++) ctx.lineTo(xAt(i,n), yHR(smaHist[i]*(1+BAND)));
    for(i=n-1;i>=0;i--) ctx.lineTo(xAt(i,n), yHR(smaHist[i]*(1-BAND)));
    ctx.closePath();
    ctx.fillStyle = 'rgba(158,106,3,.20)';
    ctx.fill();
  }

  function line(arr, yf, col, dash, wid){
    if(arr.length < 2) return;
    ctx.setLineDash(dash);
    ctx.strokeStyle = col; ctx.lineWidth = wid; ctx.lineJoin = 'round';
    ctx.beginPath();
    for(var k=0;k<arr.length;k++){
      var x = xAt(k, arr.length), y = yf(arr[k]);
      if(k) ctx.lineTo(x,y); else ctx.moveTo(x,y);
    }
    ctx.stroke();
    ctx.setLineDash([]);
  }

  line(smaHist, yHR, '#f0c674', [4,3], 1.5);   // moving average
  line(spHist,  ySP, '#58a6ff', [],    1.5);   // SpO2 (right axis)
  line(hrHist,  yHR, '#ff7b72', [],    2);     // heart rate

  // dot every sample that sits outside its band, red above / blue below
  for(i=0;i<n;i++){
    if(!smaHist[i]) continue;
    var up = hrHist[i] > smaHist[i]*(1+BAND), dn = hrHist[i] < smaHist[i]*(1-BAND);
    if(!up && !dn) continue;
    ctx.fillStyle = up ? '#ff7b72' : '#58a6ff';
    ctx.beginPath(); ctx.arc(xAt(i,n), yHR(hrHist[i]), 3, 0, 6.284); ctx.fill();
  }

  if(!n){
    ctx.fillStyle = '#5b6674'; ctx.textAlign = 'center';
    ctx.fillText('waiting for readings...', (L+R)/2, (T+B)/2);
  }
}

/* ================= DEMO =================
   A scripted run of readings: rest -> spike -> rest -> drop -> rest.
   The recovery legs are not straight jumps back to 75. After a spike the SMA is
   still elevated, so snapping straight back to rest would itself read as BELOW.
   The glide steps toward the target by at most 7% of the running average, which
   is inside the +/-10% band, so only the two intended events raise an alert. */

var demoOn = false, demoStep = 0, demoTimer = null, DEMO = [];
(function(){
  var win = [];
  function base(){ return win.length ? mean(win) : 75; }
  function emit(v, sp, ph){
    v = Math.round(v);
    DEMO.push([v, sp, ph]);
    win.push(v); if(win.length > SMA_N) win.shift();
  }
  function hold(n, v, sp, ph){ for(var i=0;i<n;i++) emit(v, sp, ph); }
  function glide(target, sp, ph){
    var guard = 0;
    while(Math.abs(base()-target) > 2 && guard++ < 40){
      var b = base();
      emit(Math.min(b*1.07, Math.max(b*0.93, target)), sp, ph);
    }
  }
  hold(12, 75, 98, 'resting');       // fills the 10-sample window
  hold(4, 116, 97, 'HR spike');      // -> ABOVE the SMA
  glide(75, 98, 'recovering'); hold(5, 75, 98, 'resting');
  hold(4,  52, 93, 'HR drop');       // -> BELOW the SMA
  glide(75, 97, 'recovering'); hold(5, 75, 98, 'resting');
})();

function toggleDemo(){
  demoOn = !demoOn;
  demoStep = 0;
  clearHist();
  if(demoTimer){ clearInterval(demoTimer); demoTimer = null; }
  dbtn.className = 'demo'+(demoOn?' on':'');
  if(demoOn){
    demoTimer = setInterval(demoTick, 450);
    demoTick();
  } else {
    dbtn.textContent = 'Run Demo (simulate high & low HR)';
    nIr.textContent = '-';
    paintSMA(); drawChart();
  }
}

function demoTick(){
  if(demoStep >= DEMO.length){ toggleDemo(); return; }   // finished -> switch off
  var d = DEMO[demoStep++];
  addReading(d[0], d[1]);
  // drive the sensor cells too, so the whole page reads consistently
  vHr.className = 'v';  nHr.textContent = d[0];
  vSp.className = 'v';  nSp.textContent = d[1];
  nTmp.textContent = '36.6';  vTmp.className = 'v';
  nIr.textContent = 'DEMO';
  hrt.className = 'hrt'+((demoStep%2)?' on':'');
  nopox.className    = 'nof hide';
  nofinger.className = 'nof hide';
  dbtn.textContent = 'Stop Demo - '+d[2]+'  ('+demoStep+'/'+DEMO.length+')';
  paintSMA(); drawChart();
}

/* ---- live sensor path ---- */
function cell(box, num, show, val, unit){
  if(show){
    box.className = 'v';
    num.textContent = val;
  } else {
    box.className = 'v dim';
    num.textContent = '--';
  }
}

function vitals(s){
  if(demoOn) return;                  // demo owns the vitals card on its own timer

  // sensor missing entirely
  nopox.className = 'nof'+(s.pox ? ' hide' : '');

  // raw IR under the threshold means nothing is on the sensor
  var finger = s.pox && s.fin;
  nofinger.className = 'nof'+((s.pox && !finger) ? '' : ' hide');

  nIr.textContent = s.pox ? s.ir : '-';

  // only trust hr / spo2 once the algorithm reports them valid
  var hrOK = finger && s.hrv && s.hr > 0;
  var spOK = finger && s.spv && s.sp > 0;
  cell(vHr, nHr, hrOK, s.hr);
  cell(vSp, nSp, spOK, s.sp);
  cell(vTmp, nTmp, s.pox, s.tmp);

  hrt.className = 'hrt'+((finger && s.beat) ? ' on' : '');

  // finger lifted -> the old window no longer describes this person
  if(!finger){ if(hrHist.length) clearHist(); }
  else if(Date.now() - lastAddMs >= MIN_GAP && (hrOK || spOK)){
    lastAddMs = Date.now();
    addReading(hrOK ? s.hr : 0, spOK ? s.sp : 0);
  }

  paintSMA();
  drawChart();
}

/* ---- status ---- */
function poll(){
  fetch('/status').then(function(r){return r.json();}).then(function(s){
    sMode.textContent = s.mode ? 'Line Follower' : 'Manual Control';
    sAct.textContent  = s.act;
    sDist.textContent = (s.dist>=999?'--':s.dist+' cm');
    sAng.textContent  = s.ang+' deg';
    sAng2.textContent = s.ang+' deg';
    sCnt.textContent  = s.cnt;
    mode.value = s.mode;
    if(s.mode) liftAll();                       // line follower took over
    padCard.style.opacity = s.mode ? .4 : 1;
    padCard.style.pointerEvents = s.mode ? 'none' : 'auto';
    obs.className = 'alert'+(s.obs?'':' hide');
    due.className = 'alert'+(s.alert?'':' hide');
    vitals(s);
  }).catch(function(){});
}

window.addEventListener('resize', drawChart);

syncTime();
loadList();
poll();
drawChart();
setInterval(poll,700);
setInterval(syncTime,60000);
</script>
</body></html>
)rawliteral";

//==========================================================
//  MOTOR FUNCTIONS
//==========================================================
// Set direction first, then speed - never the other way round
void driveMotors(bool dirL, bool dirR, int speed) {
  digitalWrite(DIR_LEFT,  dirL);
  digitalWrite(DIR_RIGHT, dirR);
  MPWM_WRITE(PWM_LEFT,  CH_LEFT,  speed);
  MPWM_WRITE(PWM_RIGHT, CH_RIGHT, speed);
}

void forward()   { driveMotors(HIGH, HIGH, MOTOR_SPEED); }
void backward()  { driveMotors(LOW,  LOW,  MOTOR_SPEED); }
void turnLeft()  { driveMotors(LOW,  HIGH, MOTOR_SPEED); }
void turnRight() { driveMotors(HIGH, LOW,  MOTOR_SPEED); }

void stopMotors() {
  MPWM_WRITE(PWM_LEFT,  CH_LEFT,  0);
  MPWM_WRITE(PWM_RIGHT, CH_RIGHT, 0);
}

// Only touches the pins when the requested action is different from what is
// already running. Re-writing the PWM registers thousands of times a second
// is what made the motors buzz and shake while sitting idle.
void applyAction(Act a) {
  currentAct = a;
  if (a == lastApplied) return;
  lastApplied = a;

  switch (a) {
    case ACT_FWD:   forward();    break;
    case ACT_BACK:  backward();   break;
    case ACT_LEFT:  turnLeft();   break;
    case ACT_RIGHT: turnRight();  break;
    default:        stopMotors(); break;
  }
}

const char* actName(Act a) {
  switch (a) {
    case ACT_FWD:   return "FWD";
    case ACT_BACK:  return "BACK";
    case ACT_LEFT:  return "LEFT";
    case ACT_RIGHT: return "RIGHT";
    default:        return "STOP";
  }
}

//==========================================================
//  ULTRASONIC
//==========================================================
long getDistance() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH, 25000);
  if (duration == 0) return 999;
  return duration * 0.0343 / 2;
}

//==========================================================
//  SERVO
//==========================================================
// Called by the Dispense Medicine button: step the servo +15 deg each press
void dispenseMedicine() {
  servoAngle += SERVO_STEP;
  if (servoAngle > SERVO_MAX) servoAngle = 0;   // full turn done, start over

  // Attach only for the move. A permanently attached servo hunts around its
  // target, and that current draw sags the rail and shakes the motors.
  if (!medServo.attached()) medServo.attach(SERVO_PIN, 500, 2400);
  medServo.write(servoAngle);
  servoBusyMs = millis();

  doseCount++;
  dispenseMs = millis();
  medAlert   = false;               // dose taken, clear the reminder banner

  Serial.printf("Dispense #%d  ->  servo %d deg\n", doseCount, servoAngle);
}

//==========================================================
//  MAX30102
//==========================================================
void resetVitals() {
  bufCount = 0;
  newSamples = 0;
  spo2Valid = 0;
  hrValid   = 0;
  spo2Val   = 0;
  hrVal     = 0;
}

// Drains the sensor FIFO without ever blocking. Called every loop pass.
void pollVitals() {
  if (!poxOK) return;

  pox.check();                         // pull any new samples from the sensor

  while (pox.available()) {
    uint32_t red = pox.getFIFORed();
    uint32_t ir  = pox.getFIFOIR();
    pox.nextSample();

    irRaw = (long)ir;
    bool nowFinger = (ir > FINGER_IR_MIN);

    // Finger lifted -> throw away the history, it is meaningless now
    if (!nowFinger) {
      if (fingerOn) resetVitals();
      fingerOn = false;
      continue;
    }
    fingerOn = true;

    if (checkForBeat(ir)) beatMs = millis();

    if (bufCount < SPO2_BUF) {
      redBuf[bufCount] = red;
      irBuf[bufCount]  = ir;
      bufCount++;
    } else {
      // rolling window: drop the oldest sample, append the newest
      memmove(redBuf, redBuf + 1, (SPO2_BUF - 1) * sizeof(uint32_t));
      memmove(irBuf,  irBuf  + 1, (SPO2_BUF - 1) * sizeof(uint32_t));
      redBuf[SPO2_BUF - 1] = red;
      irBuf[SPO2_BUF - 1]  = ir;
      newSamples++;
    }
  }

  // Recompute once a second once the window is full
  if (bufCount >= SPO2_BUF && newSamples >= RECALC_EVERY) {
    newSamples = 0;
    maxim_heart_rate_and_oxygen_saturation(irBuf, SPO2_BUF, redBuf,
                                          &spo2Val, &spo2Valid,
                                          &hrVal,   &hrValid);
  }
}

// Die temperature conversion takes ~30 ms, so only ask every few seconds
void pollTemp() {
  if (!poxOK) return;
  if (millis() - lastTempMs < 3000) return;
  lastTempMs = millis();
  dieTempC = pox.readTemperature();
}

//==========================================================
//  CLOCK + SCHEDULE
//==========================================================
void tickClock() {
  if (!timeValid) return;
  if (++cS < 60) return;
  cS = 0;
  if (++cM < 60) return;
  cM = 0;
  if (++cH < 24) return;
  cH = 0;
  cDay = (cDay + 1) % 7;
}

void checkSchedule() {
  if (!timeValid) return;
  for (int i = 0; i < MAX_SCHED; i++) {
    if (!schedList[i].used) continue;
    bool dayOk = (schedList[i].day == 7) || (schedList[i].day == cDay);
    if (dayOk && schedList[i].hh == cH && schedList[i].mm == cM) {
      if (schedList[i].firedMin != (int8_t)cM) {
        schedList[i].firedMin = (int8_t)cM;
        medAlert   = true;
        medAlertMs = millis();
        Serial.println("Medicine due");
      }
    } else if (schedList[i].mm != cM) {
      schedList[i].firedMin = -1;
    }
  }
  if (medAlert && millis() - medAlertMs > ALERT_HOLD) medAlert = false;
}

//==========================================================
//  OLED
//==========================================================
void drawOled() {
  display.clearDisplay();

  // ---- 1.5 s confirmation after a dispense press ----
  if (dispenseMs && millis() - dispenseMs < 1500) {
    display.setTextSize(2);
    display.setCursor(0, 4);
    display.println("DISPENSE");
    display.setCursor(0, 24);
    display.print("+");
    display.print(SERVO_STEP);
    display.print((char)247);       // degree symbol
    display.setTextSize(1);
    display.setCursor(0, 50);
    display.printf("Servo %d deg  Dose #%d", servoAngle, doseCount);
    display.display();
    return;
  }

  if (medAlert) {
    display.setTextSize(2);
    display.setCursor(0, 4);
    display.println("MEDICINE");
    display.setCursor(0, 24);
    display.println("TIME!");
    display.setTextSize(1);
    display.setCursor(0, 50);
    if (timeValid) {
      display.printf("%s %02d:%02d", DAY_NAMES[cDay], cH, cM);
    } else {
      display.print("Take your dose");
    }
    display.display();
    return;
  }

  // Header: current mode
  display.setTextSize(2);
  display.setCursor(0, 0);
  if (currentMode == MODE_LINE) display.println("LINE");
  else                          display.println("MANUAL");

  display.setTextSize(1);
  display.setCursor(0, 18);
  if (currentMode == MODE_LINE) display.println("FOLLOWER MODE");
  else                          display.println("WEB CONTROL MODE");

  display.drawLine(0, 30, 127, 30, SSD1306_WHITE);

  if (obstacle) {
    display.setTextSize(2);
    display.setCursor(0, 36);
    display.print("OBSTACLE");
    display.setTextSize(1);
    display.setCursor(0, 56);
    display.print(distanceCm);
    display.print(" cm");
  } else {
    display.setTextSize(2);
    display.setCursor(0, 36);
    display.print(actName(currentAct));

    display.setTextSize(1);
    display.setCursor(0, 56);
    display.print("Dist:");
    if (distanceCm >= 999) display.print("--");
    else                   display.print(distanceCm);
    display.print("cm");

    display.setCursor(74, 56);
    display.print("Sv:");
    display.print(servoAngle);
  }

  display.display();
}

//==========================================================
//  WEB HANDLERS
//==========================================================
void handleRoot() {
  server.send_P(200, "text/html", PAGE_HTML);
}

void handleCmd() {
  if (server.hasArg("c")) {
    manualCmd = server.arg("c")[0];
    lastCmdMs = millis();
  }
  server.send(200, "text/plain", "ok");
}

void handleMode() {
  if (server.hasArg("m")) {
    currentMode = (server.arg("m").toInt() == 1) ? MODE_LINE : MODE_MANUAL;
    manualCmd = 'S';
    applyAction(ACT_STOP);
  }
  server.send(200, "text/plain", "ok");
}

void handleDispense() {
  dispenseMedicine();
  server.send(200, "text/plain", String(servoAngle));
}

void handleSetTime() {
  if (server.hasArg("h") && server.hasArg("m")) {
    cDay = server.arg("d").toInt() % 7;
    cH   = server.arg("h").toInt() % 24;
    cM   = server.arg("m").toInt() % 60;
    cS   = server.arg("s").toInt() % 60;
    timeValid = true;
  }
  server.send(200, "text/plain", "ok");
}

void handleAdd() {
  for (int i = 0; i < MAX_SCHED; i++) {
    if (!schedList[i].used) {
      schedList[i].used     = true;
      schedList[i].day      = server.arg("d").toInt();
      schedList[i].hh       = server.arg("h").toInt() % 24;
      schedList[i].mm       = server.arg("m").toInt() % 60;
      schedList[i].firedMin = -1;
      break;
    }
  }
  server.send(200, "text/plain", "ok");
}

void handleDel() {
  int i = server.arg("i").toInt();
  if (i >= 0 && i < MAX_SCHED) schedList[i].used = false;
  server.send(200, "text/plain", "ok");
}

void handleList() {
  String j = "[";
  bool first = true;
  char buf[16];
  for (int i = 0; i < MAX_SCHED; i++) {
    if (!schedList[i].used) continue;
    if (!first) j += ",";
    first = false;
    sprintf(buf, "%02d:%02d", schedList[i].hh, schedList[i].mm);
    j += "{\"i\":" + String(i) +
         ",\"t\":\"" + String(buf) + "\"" +
         ",\"d\":\"" + String(DAY_NAMES[schedList[i].day > 7 ? 7 : schedList[i].day]) + "\"}";
  }
  j += "]";
  server.send(200, "application/json", j);
}

void handleStatus() {
  String j = "{\"mode\":" + String((int)currentMode) +
             ",\"act\":\"" + String(actName(currentAct)) + "\"" +
             ",\"dist\":" + String(distanceCm) +
             ",\"ang\":" + String(servoAngle) +
             ",\"cnt\":" + String(doseCount) +
             ",\"obs\":" + String(obstacle ? 1 : 0) +
             ",\"alert\":" + String(medAlert ? 1 : 0) +
             // --- MAX30102 vitals ---
             ",\"pox\":" + String(poxOK ? 1 : 0) +
             ",\"fin\":" + String(fingerOn ? 1 : 0) +
             ",\"ir\":"  + String(irRaw) +
             ",\"hr\":"  + String(hrVal) +
             ",\"hrv\":" + String(hrValid ? 1 : 0) +
             ",\"sp\":"  + String(spo2Val) +
             ",\"spv\":" + String(spo2Valid ? 1 : 0) +
             ",\"tmp\":" + String(dieTempC, 1) +
             ",\"beat\":" + String((millis() - beatMs < 250) ? 1 : 0) + "}";
  server.send(200, "application/json", j);
}

//==========================================================
//  SETUP
//==========================================================
void setup() {
  // ---- Motors safe FIRST, before anything else can hold the bus ----
  pinMode(DIR_LEFT,  OUTPUT);
  pinMode(DIR_RIGHT, OUTPUT);
  digitalWrite(DIR_LEFT,  LOW);
  digitalWrite(DIR_RIGHT, LOW);

  MPWM_ATTACH(PWM_LEFT,  CH_LEFT);
  MPWM_ATTACH(PWM_RIGHT, CH_RIGHT);
  stopMotors();

  Serial.begin(115200);
  Wire.begin(21, 22);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED not found");
    while (1);
  }
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  pinMode(TRIG_PIN, OUTPUT);
  digitalWrite(TRIG_PIN, LOW);
  pinMode(ECHO_PIN, INPUT);
  pinMode(IR_LEFT,  INPUT_PULLUP);   // pull-ups stop a loose sensor wire
  pinMode(IR_RIGHT, INPUT_PULLUP);   // from floating and faking line data

  // Motors own timer 0 (channels 0+1). Give the servo everything else.
  // Never allocate timer 0 here or the motor PWM will glitch.
  ESP32PWM::allocateTimer(1);
  ESP32PWM::allocateTimer(2);
  ESP32PWM::allocateTimer(3);
  medServo.setPeriodHertz(50);
  medServo.attach(SERVO_PIN, 500, 2400);
  medServo.write(servoAngle);
  servoBusyMs = millis();            // will detach itself shortly

  irL = irLprev = digitalRead(IR_LEFT);
  irR = irRprev = digitalRead(IR_RIGHT);

  // ---- MAX30102 on the same I2C bus as the OLED ----
  if (pox.begin(Wire, I2C_SPEED_FAST)) {
    // brightness 60, avg 4 samples, mode 2 (Red+IR), 100 Hz,
    // 411 us pulse, 4096 ADC range  ->  25 Hz output, what the algorithm wants.
    // setup() already sets LED brightness, so do NOT follow it with
    // setPulseAmplitude* calls - those would dim the LEDs back down and the
    // raw IR value would never clear the finger-detect threshold.
    pox.setup(60, 4, 2, 100, 411, 4096);
    poxOK = true;
    Serial.print("MAX30102 ready, part ID 0x");
    Serial.println(pox.readPartID(), HEX);
  } else {
    Serial.println("MAX30102 not found - vitals disabled");
  }

  for (int i = 0; i < MAX_SCHED; i++) {
    schedList[i].used = false;
    schedList[i].firedMin = -1;
  }

  // ---- WiFi Access Point ----
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  IPAddress ip = WiFi.softAPIP();
  Serial.print("AP IP: ");
  Serial.println(ip);

  server.on("/",        handleRoot);
  server.on("/cmd",     handleCmd);
  server.on("/mode",    handleMode);
  server.on("/dispense", handleDispense);
  server.on("/release",  handleDispense);   // old name kept as an alias
  server.on("/settime", handleSetTime);
  server.on("/add",     handleAdd);
  server.on("/del",     handleDel);
  server.on("/list",    handleList);
  server.on("/status",  handleStatus);
  server.onNotFound(handleRoot);
  server.begin();

  // ---- Splash ----
  display.clearDisplay();
  display.setTextSize(2);
  display.setCursor(0, 0);
  display.println("MedBot");
  display.setTextSize(1);
  display.setCursor(0, 26);
  display.print("WiFi: ");
  display.println(AP_SSID);
  display.setCursor(0, 38);
  display.print("Pass: ");
  display.println(AP_PASS);
  display.setCursor(0, 52);
  display.print("http://");
  display.println(ip);
  display.display();
  delay(3000);
}

//==========================================================
//  LOOP  (fully non-blocking)
//==========================================================
void loop() {
  server.handleClient();

  pollVitals();          // non-blocking, must run often to keep the FIFO drained
  pollTemp();

  unsigned long now = millis();

  // ---- 1 second tick: clock + schedule ----
  if (now - lastTickMs >= 1000) {
    lastTickMs = now;
    tickClock();
    checkSchedule();
  }

  // ---- release the servo once its move is done ----
  if (servoBusyMs && now - servoBusyMs > SERVO_MOVE_TIME) {
    medServo.detach();
    servoBusyMs = 0;
  }

  // ---- ultrasonic every 60 ms (with hysteresis) ----
  if (now - lastSonarMs >= 60) {
    lastSonarMs = now;
    distanceCm = getDistance();
    if (!obstacle && distanceCm < OBST_ON_CM)       obstacle = true;
    else if (obstacle && distanceCm > OBST_OFF_CM)  obstacle = false;
  }

  // ---- debounced IR read every 20 ms ----
  if (now - lastIrMs >= 20) {
    lastIrMs = now;
    bool rawL = digitalRead(IR_LEFT);
    bool rawR = digitalRead(IR_RIGHT);
    if (rawL == irLprev) irL = rawL;   // two matching samples = accepted
    if (rawR == irRprev) irR = rawR;
    irLprev = rawL;
    irRprev = rawR;
  }

  // ---- driving ----
  if (currentMode == MODE_LINE) {
    if (obstacle) {
      applyAction(ACT_STOP);
    } else {
      // LOW = BLACK, HIGH = WHITE  (irL / irR are the debounced values)
      if      (irL == LOW  && irR == LOW)  applyAction(ACT_FWD);
      else if (irL == LOW  && irR == HIGH) applyAction(ACT_LEFT);
      else if (irL == HIGH && irR == LOW)  applyAction(ACT_RIGHT);
      else                                 applyAction(ACT_STOP);
    }
  } else {
    // MANUAL: stop if the browser stopped sending (button released / page closed)
    if (now - lastCmdMs > CMD_TIMEOUT) manualCmd = 'S';

    Act want = ACT_STOP;
    switch (manualCmd) {
      case 'F': want = ACT_FWD;   break;
      case 'B': want = ACT_BACK;  break;
      case 'L': want = ACT_LEFT;  break;
      case 'R': want = ACT_RIGHT; break;
      default:  want = ACT_STOP;  break;
    }
    if (obstacle && want == ACT_FWD) want = ACT_STOP;   // safety
    applyAction(want);
  }

  // ---- OLED refresh every 200 ms ----
  if (now - lastOledMs >= 200) {
    lastOledMs = now;
    drawOled();
  }
}
