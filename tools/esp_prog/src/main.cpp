// Programator pamięci SPI (Macronix MX25L256xx, 32 MiB) i most UART przez Wi-Fi.
// Płytka: WeMos D1 R1 (ESP8266). Opis podłączenia i użycia: ../README.md
//
// Tryby pracy (rozłączne, bo GPIO13 jest jednocześnie MOSI i RX UART po swap):
//   IDLE — wszystkie linie jako wejścia, CS# podciągnięte do 3,3 V (stan po starcie);
//   SPI  — sprzętowe HSPI (GPIO12/13/14) + CS# na GPIO4; wymaga potwierdzenia,
//          że pamięć jest odłączona od konsoli;
//   UART — UART0 przełączony przez Serial.swap() na GPIO13 (RX) i GPIO15 (TX),
//          921600 8N1; SPI wyłączone, CS# podciągnięte (pamięć nieaktywna).
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <SPI.h>
#include <bearssl/bearssl_hash.h>

#include <ESP8266mDNS.h>
// Dane Wi-Fi i hasło panelu: include/secrets.h z gen-secrets.sh (poza repo).
#include "secrets.h"
#define AP_SSID "U7-PROG"                       // sieć awaryjna, gdy sieć lokalna nie odpowiada

static const int PIN_CS = 4;                    // GPIO4 (D14) -> pin 7 CS#
static const uint32_t FLASH_SIZE = 32UL << 20;
static const uint8_t JEDEC_OK[3] = {0xC2, 0x20, 0x19};

enum Mode { M_IDLE, M_SPI, M_UART };
static Mode mode = M_IDLE;
static uint32_t spiHz = 8000000;
static ESP8266WebServer web(80);
static WiFiServer bridge(2323);
static WiFiClient bridgeCli;
static WiFiServer flashSrv(2324);               // zapis sektorami (tools/esp_prog/flash.py)
static WiFiClient fcli;
static bool fAuthed;
static uint8_t fNonce[16];

// ---------- bufor odebranych danych UART (pierścień) ----------
static uint8_t ring[8192];
static uint32_t ringTotal;
static void ringPut(uint8_t c) { ring[ringTotal++ & (sizeof ring - 1)] = c; }

// wspólny bufor 4 KiB (odczyt, SHA, zapis — operacje nie działają równocześnie)
static uint8_t sec[4096], chk[256];

// ---------- pamięć SPI ----------
static inline void sel() { digitalWrite(PIN_CS, LOW); }
static inline void desel() { digitalWrite(PIN_CS, HIGH); }
static void flashCmd(uint8_t c) { sel(); SPI.transfer(c); desel(); }
static uint8_t flashReg(uint8_t c) { sel(); SPI.transfer(c); uint8_t v = SPI.transfer(0xFF); desel(); return v; }
static void flashId(uint8_t *id) { sel(); SPI.transfer(0x9F); for (int i = 0; i < 3; i++) id[i] = SPI.transfer(0xFF); desel(); }
static bool flashWait(uint32_t ms)
{
    uint32_t t = millis();
    while (flashReg(0x05) & 1) { if (millis() - t > ms) return false; yield(); }
    return true;
}
static void addr4(uint32_t a) { SPI.transfer(a >> 24); SPI.transfer(a >> 16); SPI.transfer(a >> 8); SPI.transfer(a); }
// Tryb 4-bajtowych adresów (EN4B/EX4B) działa w każdym MX25L256xx. Bit 4BYTE (CR bit 5)
// jest ulotny; po zakończeniu operacji zawsze wracamy do trybu 3-bajtowego.
static bool flashEnter4B() { flashCmd(0xB7); return flashReg(0x15) & 0x20; }
static void flashExit4B() { flashCmd(0xE9); }
static void flashRead(uint32_t a, uint8_t *b, size_t n) { sel(); SPI.transfer(0x03); addr4(a); SPI.transferBytes(nullptr, b, n); desel(); }
static bool flashErase4K(uint32_t a) { flashCmd(0x06); sel(); SPI.transfer(0x20); addr4(a); desel(); return flashWait(2000); }
static bool flashPage(uint32_t a, const uint8_t *b) { flashCmd(0x06); sel(); SPI.transfer(0x02); addr4(a); SPI.writeBytes(b, 256); desel(); return flashWait(100); }
static bool jedecOk() { uint8_t id[3]; flashId(id); return !memcmp(id, JEDEC_OK, 3); }

// ---------- tryby ----------
static void pinsFloat()
{
    SPI.end();
    pinMode(12, INPUT); pinMode(13, INPUT); pinMode(14, INPUT); pinMode(15, INPUT);
    pinMode(PIN_CS, INPUT_PULLUP);
}
static void setMode(Mode m)
{
    if (mode == M_SPI) flashExit4B();
    if (mode == M_UART) { if (bridgeCli) bridgeCli.stop(); Serial.flush(); Serial.end(); Serial.begin(115200); }
    pinsFloat();
    mode = M_IDLE;
    if (m == M_SPI) {
        pinMode(PIN_CS, OUTPUT); desel();
        SPI.begin(); SPI.setFrequency(spiHz); SPI.setDataMode(SPI_MODE0); SPI.setBitOrder(MSBFIRST);
        flashCmd(0xAB); delayMicroseconds(100);        // wybudzenie z deep power-down
        flashExit4B();
        mode = M_SPI;
    } else if (m == M_UART) {
        Serial.flush(); Serial.end();
        Serial.setRxBufferSize(4096);
        Serial.begin(921600, SERIAL_8N1);
        Serial.swap();                                  // RX = GPIO13, TX = GPIO15
        mode = M_UART;
    }
}
static const char *modeName() { return mode == M_SPI ? "SPI" : mode == M_UART ? "UART" : "IDLE"; }

// ---------- HTTP: pomocnicze ----------
// Każdy adres wymaga HTTP Digest (programator działa w sieci lokalnej).
static bool authOk() { return web.authenticate(ADMIN_USER, ADMIN_PASS); }
static bool auth()
{
    if (authOk()) return true;
    web.requestAuthentication(DIGEST_AUTH, "U7-PROG");
    return false;
}
static void sendJson(int code, const String &s) { web.send(code, "application/json", s); }
static bool needSpi()
{
    if (mode != M_SPI) { sendJson(409, "{\"error\":\"tryb SPI nieaktywny\"}"); return false; }
    return true;
}
static String hex(const uint8_t *b, size_t n)
{
    static const char *d = "0123456789abcdef"; String s;
    for (size_t i = 0; i < n; i++) { s += d[b[i] >> 4]; s += d[b[i] & 15]; }
    return s;
}

static void apiStatus()
{
    String s = "{\"mode\":\""; s += modeName(); s += "\",\"spi_hz\":"; s += spiHz;
    if (mode == M_SPI) {
        uint8_t id[3]; flashId(id);
        s += ",\"jedec\":\""; s += hex(id, 3); s += "\",\"jedec_ok\":"; s += memcmp(id, JEDEC_OK, 3) ? "false" : "true";
        uint8_t sr = flashReg(0x05), cr = flashReg(0x15);
        s += ",\"sr\":"; s += sr; s += ",\"cr\":"; s += cr;
        s += ",\"protected\":"; s += (sr & 0xBC) ? "true" : "false";
        s += ",\"qe\":"; s += (sr & 0x40) ? "true" : "false";
    }
    s += ",\"uart_bytes\":"; s += ringTotal; s += "}";
    sendJson(200, s);
}

static void apiMode()
{
    String m = web.arg("m");
    if (web.hasArg("mhz")) { uint32_t f = web.arg("mhz").toInt(); if (f >= 1 && f <= 20) spiHz = f * 1000000; }
    if (m == "spi") {
        if (web.arg("confirm") != "1") { sendJson(400, "{\"error\":\"potwierdz odseparowanie pamieci od konsoli (confirm=1)\"}"); return; }
        setMode(M_SPI);
    } else if (m == "uart") setMode(M_UART);
    else setMode(M_IDLE);
    apiStatus();
}

// Strumień odczytu: /api/read?start=0&len=33554432 (domyślnie cała pamięć)
static void apiRead()
{
    if (!needSpi()) return;
    uint32_t start = web.hasArg("start") ? strtoul(web.arg("start").c_str(), nullptr, 0) : 0;
    uint32_t len = web.hasArg("len") ? strtoul(web.arg("len").c_str(), nullptr, 0) : FLASH_SIZE;
    if (start >= FLASH_SIZE || len > FLASH_SIZE - start) { sendJson(400, "{\"error\":\"zakres\"}"); return; }
    if (!jedecOk() || !flashEnter4B()) { sendJson(500, "{\"error\":\"JEDEC lub tryb 4B\"}"); return; }
    uint8_t *buf = sec; const uint32_t BUF = sizeof sec;
    WiFiClient c = web.client();
    web.sendHeader("Content-Disposition", "attachment; filename=\"u7_backup.bin\"");
    web.setContentLength(len);
    web.send(200, "application/octet-stream", "");
    for (uint32_t a = start; a < start + len;) {
        uint32_t n = min<uint32_t>(BUF, start + len - a);
        flashRead(a, buf, n);
        if (c.write(buf, n) != n) break;                // klient przerwał
        a += n; yield();
    }
    flashExit4B();
}

// SHA-256 całej pamięci liczone na ESP (ponowny odczyt układu)
static void apiSha()
{
    if (!needSpi()) return;
    if (!jedecOk() || !flashEnter4B()) { sendJson(500, "{\"error\":\"JEDEC lub tryb 4B\"}"); return; }
    uint8_t out[32];
    br_sha256_context ctx; br_sha256_init(&ctx);
    uint32_t t = millis();
    for (uint32_t a = 0; a < FLASH_SIZE; a += sizeof sec) { flashRead(a, sec, sizeof sec); br_sha256_update(&ctx, sec, sizeof sec); yield(); }
    flashExit4B();
    br_sha256_out(&ctx, out);
    String s = "{\"sha256\":\""; s += hex(out, 32); s += "\",\"ms\":"; s += millis() - t;
    if (web.hasArg("expect")) { s += ",\"match\":"; s += web.arg("expect").equalsIgnoreCase(hex(out, 32)) ? "true" : "false"; }
    s += "}";
    sendJson(200, s);
}

// Zdjęcie bitów BP i SRWD (1 bajt WRSR: CR bez zmian, bit QE zachowany)
static void apiUnprotect()
{
    if (!needSpi()) return;
    uint8_t sr = flashReg(0x05);
    flashCmd(0x06); sel(); SPI.transfer(0x01); SPI.transfer(sr & 0x40); desel();
    flashWait(1000);
    String s = "{\"sr_before\":"; s += sr; s += ",\"sr_after\":"; s += flashReg(0x05); s += "}";
    sendJson(200, s);
}

// ---------- zapis: strumień multipart, sektor 4 KiB naraz ----------
// Sektor identyczny z zawartością układu jest pomijany. Inny: kasowanie 4 KiB,
// programowanie stron (puste 0xFF pomijane) i natychmiastowa weryfikacja.
static uint32_t wAddr, wFill, wWritten, wSkipped, wExpect;
static bool wActive, wErr;
static String wMsg;
static br_sha256_context wSha;

static void wFail(const String &m) { if (!wErr) { wErr = true; wMsg = m + " @0x" + String(wAddr, HEX); } }
static void sectorFlush()
{
    bool same = true;
    for (int o = 0; o < 4096 && same; o += 256) { flashRead(wAddr + o, chk, 256); same = !memcmp(chk, sec + o, 256); }
    if (same) wSkipped++;
    else {
        if (!flashErase4K(wAddr)) return wFail("timeout kasowania");
        for (int o = 0; o < 4096; o += 256) {
            bool ff = true;
            for (int i = 0; i < 256 && ff; i++) ff = sec[o + i] == 0xFF;
            if (!ff && !flashPage(wAddr + o, sec + o)) return wFail("timeout programowania");
        }
        for (int o = 0; o < 4096; o += 256) {
            flashRead(wAddr + o, chk, 256);
            if (memcmp(chk, sec + o, 256)) return wFail("blad weryfikacji");
        }
        wWritten++;
    }
    wAddr += 4096; wFill = 0;
}
static void writeUpload()
{
    HTTPUpload &up = web.upload();
    if (up.status == UPLOAD_FILE_START) {
        wActive = true; wErr = false; wMsg = ""; wAddr = wFill = wWritten = wSkipped = 0;
        wExpect = strtoul(web.arg("size").c_str(), nullptr, 0);
        br_sha256_init(&wSha);
        if (!authOk()) return wFail("brak autoryzacji");
        if (mode != M_SPI) return wFail("tryb SPI nieaktywny");
        if (wExpect != FLASH_SIZE) return wFail("parametr size musi wynosic 33554432");
        if (!jedecOk()) return wFail("JEDEC inny niz C2 20 19");
        if (flashReg(0x05) & 0xBC) return wFail("ochrona BP/SRWD aktywna (uzyj /api/unprotect)");
        if (!flashEnter4B()) return wFail("nie udalo sie wlaczyc trybu 4B");
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (wErr) return;
        br_sha256_update(&wSha, up.buf, up.currentSize);
        for (size_t i = 0; i < up.currentSize && !wErr;) {
            if (wAddr >= FLASH_SIZE) return wFail("plik wiekszy niz 32 MiB");
            size_t n = min<size_t>(up.currentSize - i, sizeof sec - wFill);
            memcpy(sec + wFill, up.buf + i, n); wFill += n; i += n;
            if (wFill == sizeof sec) sectorFlush();
        }
    } else if (up.status == UPLOAD_FILE_END) {
        if (!wErr && wFill) wFail("rozmiar nie jest wielokrotnoscia 4 KiB");
        if (!wErr && wAddr != FLASH_SIZE) wFail("plik krotszy niz 32 MiB");
        if (mode == M_SPI) flashExit4B();
        wActive = false;
    } else if (up.status == UPLOAD_FILE_ABORTED) {
        wFail("transfer przerwany");
        if (mode == M_SPI) flashExit4B();
        wActive = false;
    }
}
static void writeDone()
{
    if (!auth()) return;
    uint8_t out[32]; br_sha256_out(&wSha, out);
    String s = "{\"ok\":"; s += wErr ? "false" : "true";
    s += ",\"error\":\""; s += wMsg; s += "\",\"bytes\":"; s += wAddr + wFill;
    s += ",\"sectors_written\":"; s += wWritten; s += ",\"sectors_same\":"; s += wSkipped;
    s += ",\"received_sha256\":\""; s += hex(out, 32); s += "\"}";
    sendJson(wErr ? 500 : 200, s);
}

// ---------- zapis sektorami przez TCP :2324 ----------
// Protokół: ESP wysyła 16 B losowego wyzwania; klient odpowiada SHA-256(wyzwanie || ADMIN_PASS).
// ESP: 'K' (dostęp, pamięć w trybie 4B) albo 'E'/'P' (złe hasło / brak trybu SPI, JEDEC lub ochrona).
// Polecenia: 'H' adres(4, LE) -> SHA-256 sektora 4 KiB z układu (32 B);
//            'W' adres(4, LE) + 4096 B -> 'K' zapisany i zweryfikowany (lub identyczny), 'E' błąd.
static bool readN(WiFiClient &c, uint8_t *b, size_t n, uint32_t ms = 10000)
{
    uint32_t t = millis(); size_t got = 0;
    while (got < n) {
        if (!c.connected()) return false;
        int a = c.available();
        if (a > 0) { got += c.read(b + got, min<size_t>(a, n - got)); t = millis(); }
        else { if (millis() - t > ms) return false; delay(1); }
    }
    return true;
}
static void sha4k(uint32_t a, uint8_t *out)
{
    br_sha256_context x; br_sha256_init(&x);
    for (int o = 0; o < 4096; o += 256) { flashRead(a + o, chk, 256); br_sha256_update(&x, chk, 256); }
    br_sha256_out(&x, out);
}
static void flashPump()
{
    if (!fcli || !fcli.connected()) {
        if (fcli) { fcli.stop(); if (fAuthed && mode == M_SPI) flashExit4B(); fAuthed = false; }
        WiFiClient n = flashSrv.accept();
        if (!n) return;
        fcli = n; fcli.setNoDelay(true); fAuthed = false;
        for (int i = 0; i < 16; i += 4) { uint32_t r = ESP.random(); memcpy(fNonce + i, &r, 4); }
        fcli.write(fNonce, 16);
        return;
    }
    if (!fcli.available()) return;
    if (!fAuthed) {
        uint8_t r[32], e[32];
        if (!readN(fcli, r, 32)) { fcli.stop(); return; }
        br_sha256_context x; br_sha256_init(&x);
        br_sha256_update(&x, fNonce, 16); br_sha256_update(&x, ADMIN_PASS, strlen(ADMIN_PASS));
        br_sha256_out(&x, e);
        if (memcmp(r, e, 32)) { fcli.write((uint8_t)'E'); fcli.stop(); return; }
        if (mode != M_SPI || !jedecOk() || (flashReg(0x05) & 0xBC) || !flashEnter4B()) { fcli.write((uint8_t)'P'); fcli.stop(); return; }
        fAuthed = true; fcli.write((uint8_t)'K');
        return;
    }
    uint8_t h[5];
    if (!readN(fcli, h, 5)) { fcli.stop(); return; }
    uint32_t a = h[1] | h[2] << 8 | h[3] << 16 | (uint32_t)h[4] << 24;
    if (mode != M_SPI || a >= FLASH_SIZE || (a & 4095)) { fcli.write((uint8_t)'P'); fcli.stop(); return; }
    if (h[0] == 'H') { uint8_t d[32]; sha4k(a, d); fcli.write(d, 32); }
    else if (h[0] == 'W') {
        if (!readN(fcli, sec, 4096)) { fcli.stop(); return; }
        wAddr = a; wFill = 0; wErr = false; wMsg = "";
        sectorFlush();
        fcli.write((uint8_t)(wErr ? 'E' : 'K'));
    } else fcli.stop();
}

// ---------- UART ----------
static void apiUart()
{
    uint32_t from = strtoul(web.arg("from").c_str(), nullptr, 0);
    if (ringTotal - from > sizeof ring) from = ringTotal - sizeof ring;
    String s; s.reserve(ringTotal - from);
    for (uint32_t i = from; i < ringTotal; i++) s += (char)ring[i & (sizeof ring - 1)];
    web.sendHeader("X-Next", String(ringTotal));
    web.send(200, "text/plain", s);
}
static void apiUartSend()
{
    if (mode != M_UART) { sendJson(409, "{\"error\":\"tryb UART nieaktywny\"}"); return; }
    String d = web.arg("plain"); Serial.write((const uint8_t *)d.c_str(), d.length());
    sendJson(200, "{\"ok\":true}");
}
static void uartPump()
{
    if (mode != M_UART) return;
    if (!bridgeCli || !bridgeCli.connected()) { WiFiClient n = bridge.accept(); if (n) bridgeCli = n; }
    uint8_t b[256]; size_t n;
    while ((n = Serial.available()) > 0) {
        n = Serial.readBytes(b, min<size_t>(n, sizeof b));
        for (size_t i = 0; i < n; i++) ringPut(b[i]);
        if (bridgeCli && bridgeCli.connected()) bridgeCli.write(b, n);
    }
    while (bridgeCli && bridgeCli.connected() && (n = bridgeCli.available()) > 0) {
        n = bridgeCli.read(b, min<size_t>(n, sizeof b));
        Serial.write(b, n);
    }
}

// ---------- panel WWW ----------
static const char PAGE[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="pl"><meta charset="utf-8">
<meta name="viewport" content="width=device-width"><title>U7 programator</title>
<style>body{font:14px system-ui;margin:16px;max-width:900px}fieldset{margin:10px 0}button{margin:2px}
pre{background:#111;color:#ddd;height:320px;overflow:auto;padding:6px;white-space:pre-wrap}#st{background:#eee;padding:6px}</style>
<h2>U7 BL-903: programator SPI i UART</h2><div id="st">...</div>
<fieldset><legend>Tryb</legend>
<button onclick="mode('idle')">IDLE (linie odłączone)</button>
<label><input type="checkbox" id="sep"> pamięć odseparowana od konsoli</label>
<button onclick="mode('spi')">SPI</button> MHz <input id="mhz" value="8" size="2">
<button onclick="mode('uart')">UART 921600</button></fieldset>
<fieldset><legend>Pamięć (tryb SPI)</legend>
<button onclick="st()">JEDEC / status</button>
<a href="/api/read"><button>Pobierz backup (32 MiB)</button></a>
<button onclick="sha()">SHA-256 układu</button> oczekiwany: <input id="exp" size="66"><br>
<input type="file" id="f"> <button onclick="wr()">Zapisz do pamięci</button> <progress id="p" max="1" value="0"></progress>
<div id="out"></div></fieldset>
<fieldset><legend>Terminal UART (tryb UART, też TCP :2323)</legend><pre id="t"></pre>
<input id="tx" size="60"> <button onclick="snd()">Wyślij + CRLF</button></fieldset>
<script>
const $=i=>document.getElementById(i);let nx=0;
async function j(u,o){const r=await fetch(u,o);const t=await r.text();$('out').textContent=t;try{return JSON.parse(t)}catch(e){return{}}}
async function st(){const s=await j('/api/status');$('st').textContent=JSON.stringify(s)}
async function mode(m){if(m=='spi'&&!$('sep').checked){alert('Najpierw potwierdź odseparowanie pamięci od konsoli.');return}
 await j('/api/mode?m='+m+'&confirm=1&mhz='+$('mhz').value);st()}
async function sha(){$('out').textContent='liczę (~1 min)...';await j('/api/sha256'+($('exp').value?'?expect='+$('exp').value.trim():''))}
function wr(){const f=$('f').files[0];if(!f)return;if(f.size!=33554432){alert('Plik musi mieć 33554432 B');return}
 if(!confirm('Zapisać '+f.name+' do pamięci?'))return;const fd=new FormData();fd.append('f',f);
 const x=new XMLHttpRequest();x.open('POST','/api/write?size='+f.size);x.upload.onprogress=e=>$('p').value=e.loaded/e.total;
 x.onload=()=>{$('out').textContent=x.responseText;st()};x.send(fd)}
async function snd(){await fetch('/api/uart/send',{method:'POST',body:$('tx').value+'\r\n'});$('tx').value=''}
setInterval(async()=>{try{const r=await fetch('/api/uart?from='+nx);const t=await r.text();nx=+r.headers.get('X-Next');
 if(t){const e=$('t');e.textContent=(e.textContent+t).slice(-60000);e.scrollTop=1e9}}catch(e){}},400);st();
</script></html>)HTML";

void setup()
{
    Serial.begin(115200);
    pinsFloat();
    // sieć lokalna; po 25 s bez połączenia — własny punkt dostępowy
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.hostname("u7-prog");
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    for (uint32_t t = millis(); WiFi.status() != WL_CONNECTED && millis() - t < 25000;) delay(100);
    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("\nU7-PROG: %s, http://%s/ (u7-prog.local)\n", WIFI_SSID, WiFi.localIP().toString().c_str());
        MDNS.begin("u7-prog");
        MDNS.addService("http", "tcp", 80);
    } else {
        WiFi.mode(WIFI_AP);
        WiFi.softAP(AP_SSID, AP_PASS);
        Serial.printf("\nU7-PROG: brak sieci %s, AP %s, http://%s/\n", WIFI_SSID, AP_SSID, WiFi.softAPIP().toString().c_str());
    }
    web.on("/", [] { if (auth()) web.send_P(200, "text/html", PAGE); });
    web.on("/api/status", [] { if (auth()) apiStatus(); });
    web.on("/api/mode", [] { if (auth()) apiMode(); });
    web.on("/api/read", [] { if (auth()) apiRead(); });
    web.on("/api/sha256", [] { if (auth()) apiSha(); });
    web.on("/api/unprotect", HTTP_POST, [] { if (auth()) apiUnprotect(); });
    web.on("/api/write", HTTP_POST, writeDone, writeUpload);
    web.on("/api/uart", [] { if (auth()) apiUart(); });
    web.on("/api/uart/send", HTTP_POST, [] { if (auth()) apiUartSend(); });
    web.begin();
    bridge.begin();
    flashSrv.begin();
}

void loop()
{
    web.handleClient();
    MDNS.update();
    uartPump();
    flashPump();
}
