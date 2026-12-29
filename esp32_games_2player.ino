// ESP32 Mini Games - ST7735 1.8" (160x128) - phone controller
// Libraries: "Adafruit ST7735 and ST7789" + "Adafruit GFX" + "WebSockets" (Markus Sattler)
#include <WiFi.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>

#define TFT_CS 5
#define TFT_DC 2
#define TFT_RST 4   // SDA=23, SCK=18

Adafruit_ST7735 tft(TFT_CS, TFT_DC, TFT_RST);
GFXcanvas16 *g;
WebServer server(80);
WebSocketsServer ws(81);

enum { U, D, L, R, A, B };
bool held[2][6], tap[2][6];
int owner[2] = {-1, -1};           // websocket id of player 1 and 2
bool duo = false;                  // true when the current game has 2 players
int winner = 0;
bool hit(int k, int p = 0) { bool t = tap[p][k]; tap[p][k] = false; return t; }
uint8_t frame8[160 * 128];         // screen copy for phones (RGB332)

const char PAGE[] PROGMEM = R"HTML(<!DOCTYPE html><meta name=viewport content="width=device-width,initial-scale=1,user-scalable=no">
<style>body{background:#111;color:#fff;font-family:sans-serif;text-align:center;user-select:none;-webkit-user-select:none}
button{width:80px;height:80px;margin:4px;font-size:30px;border:0;border-radius:18px;background:#333;color:#fff;touch-action:none}
.a{background:#0a7}.b{background:#c33}</style>
<canvas id=c width=160 height=128 style="width:100%;max-width:480px;image-rendering:pixelated;background:#000"></canvas>
<div id=p>connecting...</div>
<div><button data-k=0>&#9650;</button></div>
<div><button data-k=2>&#9664;</button><button data-k=1>&#9660;</button><button data-k=3>&#9654;</button></div>
<br><button class=b data-k=5>B</button> &nbsp; <button class=a data-k=4>A</button>
<script>
const x=c.getContext('2d'),im=x.createImageData(160,128);
let w;
function link(){
 w=new WebSocket('ws://'+location.hostname+':81');w.binaryType='arraybuffer';
 w.onmessage=e=>{
  if(typeof e.data=='string'){p.textContent=e.data;return}
  const d=new Uint8Array(e.data);
  for(let i=0;i<d.length;i++){const v=d[i],j=i*4;
   im.data[j]=(v>>5)*36;im.data[j+1]=(v>>2&7)*36;im.data[j+2]=(v&3)*85;im.data[j+3]=255}
  x.putImageData(im,0,0)};
 w.onclose=()=>{p.textContent='reconnecting...';setTimeout(link,1000)};
}
link();
const send=(k,s)=>w.readyState==1&&w.send(k+''+s);
document.querySelectorAll('button').forEach(b=>{
 b.onpointerdown=e=>{e.preventDefault();send(b.dataset.k,1)};
 b.onpointerup=b.onpointercancel=b.onpointerleave=()=>send(b.dataset.k,0);
 b.oncontextmenu=e=>e.preventDefault();
});
</script>)HTML";

const char *NAMES[] = {"Snake", "Pong", "Breakout", "Flappy", "Dodge", "Shooter"};
const int N = 6;
int game = -1, sel = 0, score = 0;
bool over = false;

// shared variables
int sx[2][200], sy[2][200], len[2], dx[2], dy[2], fx, fy, pts[2];
float px, px2, py, bx, by, vx, vy, cpu;
bool bricks[5][10];
int ox[6], oy[6];
int shotX[2], shotY[2];

bool onSnake(int x, int y) {
  for (int p = 0; p <= duo; p++) for (int i = 0; i < len[p]; i++) if (sx[p][i] == x && sy[p][i] == y) return true;
  return false;
}

void food() {
  do { fx = random(32); fy = random(2, 25); } while (onSnake(fx, fy));
}

void serve() { bx = 80; by = 70; vx = random(2) ? 2 : -2; vy = -2; }

void start() {
  score = 0; over = false;
  duo = owner[0] >= 0 && owner[1] >= 0 && (game == 0 || game == 1 || game == 4 || game == 5);
  winner = 0; pts[0] = pts[1] = 0; px2 = 110;
  memset(tap, 0, sizeof(tap));
  for (int p = 0; p < 2; p++) {
    len[p] = 4; dx[p] = p ? -1 : 1; dy[p] = 0; shotY[p] = -10;
    for (int i = 0; i < 4; i++) { sx[p][i] = p ? 21 + i : 10 - i; sy[p][i] = p ? 18 : 8; }
  }
  food();
  px = 68; py = 54; cpu = 54; serve();
  for (int r = 0; r < 5; r++) for (int c = 0; c < 10; c++) bricks[r][c] = true;
  if (game == 3) { py = 60; vy = 0; }
  for (int i = 0; i < 6; i++) {
    ox[i] = (game == 3) ? 160 + i * 60 : random(152);
    oy[i] = (game == 3) ? random(25, 70) : -i * 25;
  }
}

void text(const char *s, int x, int y, uint16_t c, int sz = 1) {
  g->setTextSize(sz); g->setTextColor(c); g->setCursor(x, y); g->print(s);
}

void snake() {
  for (int p = 0; p <= duo; p++) {
    if (hit(U, p) && dy[p] == 0) { dx[p] = 0; dy[p] = -1; }
    else if (hit(D, p) && dy[p] == 0) { dx[p] = 0; dy[p] = 1; }
    else if (hit(L, p) && dx[p] == 0) { dx[p] = -1; dy[p] = 0; }
    else if (hit(R, p) && dx[p] == 0) { dx[p] = 1; dy[p] = 0; }
  }
  static uint32_t last = 0;
  if (millis() - last > 160) {
    last = millis();
    int nx[2], ny[2]; bool dead[2] = {false, false};
    for (int p = 0; p <= duo; p++) {
      nx[p] = sx[p][0] + dx[p]; ny[p] = sy[p][0] + dy[p];
      dead[p] = nx[p] < 0 || nx[p] > 31 || ny[p] < 2 || ny[p] > 24 || onSnake(nx[p], ny[p]);
    }
    if (duo && nx[0] == nx[1] && ny[0] == ny[1]) dead[0] = dead[1] = true;
    if (dead[0] || dead[1]) {
      over = true; winner = dead[0] && dead[1] ? 0 : (dead[0] ? 2 : 1);
      return;
    }
    for (int p = 0; p <= duo; p++) {
      bool eat = nx[p] == fx && ny[p] == fy;
      if (eat && len[p] < 200) { len[p]++; score++; }
      for (int i = len[p] - 1; i > 0; i--) { sx[p][i] = sx[p][i-1]; sy[p][i] = sy[p][i-1]; }
      sx[p][0] = nx[p]; sy[p][0] = ny[p];
      if (eat) food();
    }
  }
  for (int p = 0; p <= duo; p++)
    for (int i = 0; i < len[p]; i++) g->fillRect(sx[p][i]*5, sy[p][i]*5, 4, 4, p ? ST77XX_CYAN : ST77XX_GREEN);
  g->fillRect(fx*5, fy*5, 4, 4, ST77XX_RED);
}

void pong() {
  if (held[0][U]) py -= 3;
  if (held[0][D]) py += 3;
  py = constrain(py, 10, 104);
  if (duo) {
    if (held[1][U]) cpu -= 3;
    if (held[1][D]) cpu += 3;
    cpu = constrain(cpu, 10, 104);
  } else cpu += constrain(by - 12 - cpu, -1.6f, 1.6f);
  bx += vx; by += vy;
  if (by < 10 || by > 125) vy = -vy;
  if (vx < 0 && bx < 8 && by > py - 3 && by < py + 27) { vx = -vx * 1.05; score++; }
  if (vx > 0 && bx > 151 && by > cpu - 3 && by < cpu + 27) vx = -vx;
  if (duo) {                       // first to 5
    if (bx < 0) { pts[1]++; serve(); }
    if (bx > 160) { pts[0]++; serve(); }
    if (pts[0] == 5 || pts[1] == 5) { over = true; winner = pts[0] == 5 ? 1 : 2; }
    g->setCursor(66, 0); g->setTextColor(ST77XX_WHITE); g->printf("%d - %d", pts[0], pts[1]);
  } else {
    if (bx < 0) over = true;
    if (bx > 160) { score += 5; serve(); }
  }
  g->fillRect(3, py, 4, 24, ST77XX_CYAN);
  g->fillRect(153, cpu, 4, 24, ST77XX_RED);
  g->fillCircle(bx, by, 2, ST77XX_WHITE);
}

void breakout() {
  if (held[0][L]) px -= 4;
  if (held[0][R]) px += 4;
  px = constrain(px, 0, 132);
  bx += vx; by += vy;
  if (bx < 2 || bx > 157) vx = -vx;
  if (by < 11) vy = -vy;
  if (vy > 0 && by > 117 && by < 122 && bx > px - 2 && bx < px + 30) {
    vy = -vy; vx = (bx - (px + 14)) / 5;
  }
  if (by > 128) over = true;
  int r = ((int)by - 16) / 8, c = (int)bx / 16;
  if (by >= 16 && r < 5 && c >= 0 && c < 10 && bricks[r][c]) { bricks[r][c] = false; vy = -vy; score++; }
  bool left = false;
  for (int i = 0; i < 5; i++) for (int j = 0; j < 10; j++) if (bricks[i][j]) {
    left = true; g->fillRect(j*16+1, 16+i*8, 14, 6, i % 2 ? ST77XX_ORANGE : ST77XX_MAGENTA);
  }
  if (!left) { for (int i = 0; i < 5; i++) for (int j = 0; j < 10; j++) bricks[i][j] = true; serve(); }
  g->fillRect(px, 120, 28, 4, ST77XX_CYAN);
  g->fillCircle(bx, by, 2, ST77XX_WHITE);
}

void flappy() {
  if (hit(A) || hit(U)) vy = -3;
  vy += 0.25; py += vy;
  if (py < 10 || py > 122) over = true;
  for (int i = 0; i < 3; i++) {
    ox[i] -= 2;
    if (ox[i] < -16) { ox[i] += 180; oy[i] = random(25, 70); }
    if (ox[i] == 20 || ox[i] == 19) score++;
    g->fillRect(ox[i], 10, 16, oy[i] - 10, ST77XX_GREEN);
    g->fillRect(ox[i], oy[i] + 42, 16, 128, ST77XX_GREEN);
    if (ox[i] < 34 && ox[i] + 16 > 26 && (py - 4 < oy[i] || py + 4 > oy[i] + 42)) over = true;
  }
  g->fillCircle(30, py, 4, ST77XX_YELLOW);
}

void dodge() {
  if (held[0][L]) px -= 4;
  if (held[0][R]) px += 4;
  if (held[1][L]) px2 -= 4;
  if (held[1][R]) px2 += 4;
  px = constrain(px, 0, 148); px2 = constrain(px2, 0, 148);
  for (int i = 0; i < 6; i++) {
    oy[i] += 2 + score / 20;
    if (oy[i] > 128) { oy[i] = -random(10, 60); ox[i] = random(152); score++; }
    g->fillRect(ox[i], oy[i], 8, 8, ST77XX_RED);
    if (oy[i] + 8 > 116 && oy[i] < 126) {
      bool h1 = ox[i] + 8 > px && ox[i] < px + 12;
      bool h2 = duo && ox[i] + 8 > px2 && ox[i] < px2 + 12;
      if (h1 || h2) { over = true; winner = duo ? (h1 && h2 ? 0 : (h1 ? 2 : 1)) : 0; }
    }
  }
  g->fillRect(px, 116, 12, 10, ST77XX_CYAN);
  if (duo) g->fillRect(px2, 116, 12, 10, ST77XX_YELLOW);
}

void shooter() {                   // 2 players = co-op
  static uint8_t tick; tick++;
  for (int p = 0; p <= duo; p++) {
    float &x = p ? px2 : px;
    if (held[p][L]) x -= 4;
    if (held[p][R]) x += 4;
    x = constrain(x, 0, 148);
    if (hit(A, p) && shotY[p] < 0) { shotX[p] = x + 5; shotY[p] = 112; }
    if (shotY[p] >= 0) { shotY[p] -= 6; g->fillRect(shotX[p], shotY[p], 2, 6, ST77XX_YELLOW); }
    g->fillTriangle(x, 124, x + 6, 112, x + 12, 124, p ? ST77XX_MAGENTA : ST77XX_CYAN);
  }
  for (int i = 0; i < 6; i++) {
    if (tick % 2 == 0) oy[i]++;
    if (oy[i] > 108) over = true;
    for (int p = 0; p <= duo; p++)
      if (shotY[p] >= 0 && shotX[p] + 2 > ox[i] && shotX[p] < ox[i] + 8 && shotY[p] < oy[i] + 8 && shotY[p] + 6 > oy[i]) {
        score++; shotY[p] = -10; oy[i] = -random(5, 50); ox[i] = random(152);
      }
    g->fillRect(ox[i], oy[i], 8, 8, ST77XX_GREEN);
  }
}

void onWs(uint8_t id, WStype_t type, uint8_t *d, size_t n) {
  int p = owner[0] == id ? 0 : (owner[1] == id ? 1 : -1);
  if (type == WStype_CONNECTED) {
    p = owner[0] < 0 ? 0 : (owner[1] < 0 ? 1 : -1);
    if (p >= 0) owner[p] = id;
    ws.sendTXT(id, p == 0 ? "PLAYER 1" : p == 1 ? "PLAYER 2" : "Nanonood lang");
  } else if (type == WStype_DISCONNECTED && p >= 0) {
    owner[p] = -1; memset(held[p], 0, 6);
    if (duo) { duo = false; game = -1; }
  } else if (type == WStype_TEXT && p >= 0 && n == 2) {
    int k = d[0] - '0';
    if (k >= 0 && k < 6) { held[p][k] = d[1] == '1'; if (held[p][k]) tap[p][k] = true; }
  }
}

void setup() {
  tft.initR(INITR_BLACKTAB);
  tft.setRotation(1);
  g = new GFXcanvas16(160, 128);
  WiFi.softAP("ESP32-Games", "12345678");
  server.on("/", [] { server.send_P(200, "text/html", PAGE); });
  server.begin();
  ws.begin();
  ws.onEvent(onWs);
}

void loop() {
  server.handleClient();
  ws.loop();
  static uint32_t frame = 0;
  if (millis() - frame < 33) return;
  frame = millis();
  g->fillScreen(ST77XX_BLACK);

  if (game < 0) {
    if (hit(U) | hit(U, 1)) sel = (sel + N - 1) % N;
    if (hit(D) | hit(D, 1)) sel = (sel + 1) % N;
    text("MINI GAMES", 20, 4, ST77XX_YELLOW, 2);
    for (int i = 0; i < N; i++)
      text(NAMES[i], 50, 28 + i * 13, i == sel ? ST77XX_GREEN : ST77XX_WHITE);
    text(">", 38, 28 + sel * 13, ST77XX_GREEN);
    text(owner[0] >= 0 && owner[1] >= 0 ? "2 PLAYERS READY" : "192.168.4.1", 34, 115, ST77XX_CYAN);
    if (hit(A) | hit(A, 1)) { game = sel; start(); }
  } else if (hit(B) | hit(B, 1)) {
    game = -1;
  } else if (over) {
    text("GAME OVER", 26, 40, ST77XX_RED, 2);
    g->setCursor(56, 68); g->setTextSize(1); g->setTextColor(ST77XX_WHITE);
    if (duo && winner) g->printf("Panalo: P%d", winner);
    else if (duo && game != 5) g->print("TABLA");
    else g->printf("Score: %d", score);
    text("A=ulit  B=menu", 38, 90, ST77XX_CYAN);
    if (hit(A) | hit(A, 1)) start();
  } else {
    switch (game) {
      case 0: snake(); break;
      case 1: pong(); break;
      case 2: breakout(); break;
      case 3: flappy(); break;
      case 4: dodge(); break;
      case 5: shooter(); break;
    }
    g->setTextSize(1); g->setTextColor(ST77XX_WHITE); g->setCursor(2, 0); g->print(score);
  }
  tft.drawRGBBitmap(0, 0, g->getBuffer(), 160, 128);

  static uint32_t sent = 0;        // mirror to phones, about 10 fps
  if (millis() - sent > 100) {
    sent = millis();
    uint16_t *src = g->getBuffer();
    for (int i = 0; i < 160 * 128; i++) {
      uint16_t c = src[i];
      frame8[i] = ((c >> 8) & 0xE0) | ((c >> 6) & 0x1C) | ((c >> 3) & 0x03);
    }
    ws.broadcastBIN(frame8, sizeof(frame8));
  }
}
