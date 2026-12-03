#include <WiFi.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <OneWire.h>
#include <DallasTemperature.h>

// ====== EDITA ESTOS 3 DATOS ======
const char* WIFI_SSID = "";
const char* WIFI_PASS = "";
const char* API_KEY   = "";   // Write API Key de ThingSpeak
// =================================

#define PIN_DS18B20 14   // P14
#define PIN_TDS 36       // SVP
#define ANCHO 128
#define ALTO 64          // si tu pantalla es de 128x32, cambia a 32

const unsigned long INTERVALO_ENVIO = 20000;          // ms (ThingSpeak gratis: minimo 15 s)
const unsigned long INTERVALO_REINTENTO_WIFI = 30000; // ms

Adafruit_SSD1306 display(ANCHO, ALTO, &Wire, -1);
OneWire oneWire(PIN_DS18B20);
DallasTemperature sensors(&oneWire);

bool oledOK = false;
bool primerEnvio = true;
bool envioOK = false;
unsigned long ultimoEnvio = 0;
unsigned long ultimoIntentoWiFi = 0;

void iniciarWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("Conectando a WiFi");
  unsigned long t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) {
    delay(250);
    Serial.print(".");
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("WiFi OK. IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("No se pudo conectar al WiFi (reintentara luego)");
  }
}

// Reintenta sin bloquear el programa
void vigilarWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;
  if (millis() - ultimoIntentoWiFi < INTERVALO_REINTENTO_WIFI) return;
  ultimoIntentoWiFi = millis();
  Serial.println("WiFi caido. Reintentando...");
  WiFi.disconnect();
  WiFi.begin(WIFI_SSID, WIFI_PASS);
}

// Field 1 = temperatura, Field 2 = TDS, Field 3 = EC
bool enviarThingSpeak(bool tempValida, float temp, float tds, float ec) {
  if (WiFi.status() != WL_CONNECTED) return false;

  String url = String("http://api.thingspeak.com/update?api_key=") + API_KEY;
  if (tempValida) url += "&field1=" + String(temp, 2);
  url += "&field2=" + String(tds, 0);
  url += "&field3=" + String(ec, 0);

  HTTPClient http;
  http.setConnectTimeout(5000);
  http.setTimeout(8000);
  http.begin(url);
  int codigo = http.GET();
  String respuesta = (codigo > 0) ? http.getString() : "";
  http.end();

  Serial.print("ThingSpeak -> HTTP ");
  Serial.print(codigo);
  Serial.print(" | respuesta: ");
  Serial.println(respuesta);

  return (codigo == 200 && respuesta != "0");
}

void mostrarPantalla(bool tempValida, float temp, float tds, float ec) {
  if (!oledOK) return;
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print("Calidad de agua ");
  display.print(WiFi.status() == WL_CONNECTED ? (envioOK ? "[OK]" : "[..]") : "[X]");

  display.setTextSize(2);
  display.setCursor(0, 14);
  if (tempValida) { display.print(temp, 1); display.println(" C"); }
  else            { display.println("-- C"); }

  display.setCursor(0, 36);
  display.print(tds, 0);
  display.println(" ppm");

  display.setTextSize(1);
  display.setCursor(0, 56);
  display.print("EC ");
  display.print(ec, 0);
  display.print(" uS/cm");
  display.display();
}

void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);
  sensors.begin();
  analogSetPinAttenuation(PIN_TDS, ADC_11db);

  oledOK = display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  if (oledOK) {
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.println("Conectando WiFi...");
    display.display();
  } else {
    Serial.println("OLED no encontrada: se sigue sin pantalla");
  }

  iniciarWiFi();
}

void loop() {
  vigilarWiFi();

  // --- Temperatura ---
  sensors.requestTemperatures();
  float temp = sensors.getTempCByIndex(0);
  // -127 = sensor desconectado, 85 = valor de arranque/falla del DS18B20
  bool tempValida = (temp != DEVICE_DISCONNECTED_C) && (temp != 85.0) && (temp > -55.0) && (temp < 125.0);
  float tempComp = tempValida ? temp : 25.0;   // solo para compensar el TDS

  // --- TDS y EC ---
  long suma = 0;
  for (int i = 0; i < 20; i++) {
    suma += analogReadMilliVolts(PIN_TDS);
    delay(10);
  }
  float voltaje = (suma / 20.0) / 1000.0;
  float vComp = voltaje / (1.0 + 0.02 * (tempComp - 25.0));

  float ec = 133.42 * vComp * vComp * vComp
           - 255.86 * vComp * vComp
           + 857.39 * vComp;          // uS/cm
  if (ec < 0) ec = 0;
  float tds = ec * 0.5;               // ppm

  // --- Envio a ThingSpeak cada 20 s ---
  if (primerEnvio || millis() - ultimoEnvio >= INTERVALO_ENVIO) {
    envioOK = enviarThingSpeak(tempValida, temp, tds, ec);
    ultimoEnvio = millis();
    primerEnvio = false;
  }

  Serial.print("Temp: ");
  if (tempValida) Serial.print(temp); else Serial.print("--");
  Serial.print(" C | V: "); Serial.print(voltaje, 3);
  Serial.print(" | TDS: "); Serial.print(tds, 0);
  Serial.print(" ppm | EC: "); Serial.print(ec, 0);
  Serial.println(" uS/cm");

  mostrarPantalla(tempValida, temp, tds, ec);

  delay(1000);
}