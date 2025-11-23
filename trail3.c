#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Math.h>

// ------------------------------------
// 1. WiFi Credentials (***MUST BE CHANGED***)
// ------------------------------------
char ssid[] = "******";           // !! REPLACE with your WiFi Network Name !!
char password[] = "*******";       // !! REPLACE with your WiFi Password !!

// Define the web server on HTTP port 80
WebServer server(80);

// ------------------------------------
// 2. Hardware Pin Definitions (FireBeetle 2 ESP32-S3)
// ------------------------------------
const int MIC_PIN = 4; // Microphone (MAX9814) -> A0
const int SPEAKER_PIN = 10; // Speaker (DFRobot Digital Speaker V2.0) -> D10
// OLED Display (I2C) -> GPIO 1 (SDA) and GPIO 2 (SCL)
#define SCREEN_WIDTH 128    
#define SCREEN_HEIGHT 64    
#define OLED_RESET -1       
#define SCREEN_ADDRESS 0x3C 
#define I2C_SDA 1
#define I2C_SCL 2

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// ------------------------------------
// 3. Sound & Alert Configuration 
// ------------------------------------
const int ADC_BIAS = 1886;      // **UPDATE THIS with your actual calibrated quiet average**
const int ALERT_THRESHOLD = 20; // Adjusted for better sensitivity (Clap detection)

const int SAMPLE_WINDOW_MS = 30; 
const int SAMPLE_RATE = 2000;    
const int NUM_SAMPLES = SAMPLE_WINDOW_MS * SAMPLE_RATE / 1000; 

unsigned long lastAlertTime = 0; // Renamed from lastConnectionTime
const long alertInterval = 10000; // 10 seconds cool-down between alerts
float currentRMS = 0.0;
bool isAlertActive = false;

// ------------------------------------
// Function Prototypes
// ------------------------------------
float calculateRMS();
void playAlertSound();
void handleRoot();
String createHtmlPage(float rms, bool alertStatus);

// ------------------------------------
// SETUP
// ------------------------------------
void setup() {
  Serial.begin(115200);
  
  // Configure peripherals
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);
  pinMode(SPEAKER_PIN, OUTPUT);
  Wire.begin(I2C_SDA, I2C_SCL); 

  // Initialize OLED
  if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    Serial.println(F("OLED init failed. Check address/wiring."));
    for (;;);
  }
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("Web Server Init");
  display.display();

  // Connect to Wi-Fi
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
  }
  
  // Set up Web Server Handlers
  server.on("/", handleRoot);
  server.begin(); // Start the server

  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("SERVER READY");
  display.setCursor(0, 10);
  display.println("IP:");
  display.setCursor(0, 20);
  display.println(WiFi.localIP()); // Display the IP address
  display.display();
  Serial.print("Web Server IP: ");
  Serial.println(WiFi.localIP());
}

// ------------------------------------
// MAIN LOOP
// ------------------------------------
void loop() {
  // 1. Handle Web Server Requests (Essential!)
  server.handleClient();
  
  // 2. Calculate Sound Level (RMS)
  currentRMS = calculateRMS();
  
  // 3. Alert Logic
  if (currentRMS > ALERT_THRESHOLD) {
    if (millis() - lastAlertTime > alertInterval) {
      lastAlertTime = millis();
      isAlertActive = true; // Set alert state to TRUE
      
      Serial.println("!!! ALERT TRIGGERED !!!");
      playAlertSound();
    } 
  } else {
    // If RMS is below threshold, reset alert state after 5 seconds to show status clear
    if (millis() - lastAlertTime > 5000) {
        isAlertActive = false; 
    }
  }
  
  // 4. Update OLED Display (Reflects current state)
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println(isAlertActive ? "ALERT ACTIVE!" : "Monitoring..."); 
  
  display.setTextSize(2);
  display.setCursor(0, 15);
  display.print("RMS: ");
  display.println((int)currentRMS);

  display.setTextSize(1);
  display.setCursor(0, 35);
  display.print("Thresh: ");
  display.print(ALERT_THRESHOLD);
  
  display.setCursor(0, 50);
  display.println(WiFi.localIP());
  display.display();
}

// ------------------------------------
// SERVER FUNCTION DEFINITIONS
// ------------------------------------

void handleRoot() {
  String html = createHtmlPage(currentRMS, isAlertActive);
  server.send(200, "text/html", html);
}

String createHtmlPage(float rms, bool alertStatus) {
  String color = alertStatus ? "red" : "green";
  String statusText = alertStatus ? "LOUD NOISE ALERT!" : "Quiet - Monitoring";
  
  String html = "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width, initial-scale=1'><meta http-equiv='refresh' content='2'>";
  html += "<title>ESP32 Noise Monitor</title>";
  html += "<style>body{text-align: center; font-family: sans-serif;} h1{font-size: 2.5em; color: #333;} .status-box{padding: 20px; margin: 20px auto; width: 80%; border-radius: 10px; color: white; transition: background-color 0.5s;}</style></head><body>";
  html += "<h1>ESP32 Noise Alert Status</h1>";
  html += "<p>Access via: " + WiFi.localIP().toString() + "</p>";
  
  // Status Box
  html += "<div class='status-box' style='background-color: " + color + ";'>";
  html += "<h2>STATUS: " + statusText + "</h2>";
  html += "</div>";
  
  // RMS Value Display
  html += "<h3>Current RMS Level: " + String((int)rms) + "</h3>";
  html += "<p>Threshold Set at: " + String(ALERT_THRESHOLD) + "</p>";

  html += "</body></html>";
  return html;
}

// ------------------------------------
// UTILITY FUNCTION DEFINITIONS
// ------------------------------------

float calculateRMS() {
  unsigned long startMillis = millis();
  unsigned long sumOfSquares = 0;
  int sampleCount = 0;
  
  while (millis() - startMillis < SAMPLE_WINDOW_MS) {
    int rawReading = analogRead(MIC_PIN);
    int signal = rawReading - ADC_BIAS;
    sumOfSquares += (long)signal * signal;
    sampleCount++;
    delayMicroseconds(1000000L / SAMPLE_RATE); 
  }
  if (sampleCount > 0) {
    return sqrt((float)sumOfSquares / sampleCount);
  }
  return 0.0;
}

void playAlertSound() {
  tone(SPEAKER_PIN, 1000, 200); 
  delay(250);
  tone(SPEAKER_PIN, 800, 200);  
  delay(250);
  noTone(SPEAKER_PIN);
}
