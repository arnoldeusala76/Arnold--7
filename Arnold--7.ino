
#define ENABLE_USER_AUTH
#define ENABLE_DATABASE

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <FirebaseClient.h>
#include <DHT.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <Preferences.h>
#include <time.h>

// =====================================================
// ARNOLD ACTIVITY 7
// DHT11 + PIR + TWO INDEPENDENT LEDs
// FIREBASE + WIFI MANAGER + LITTLEFS
// =====================================================

// ---------------- FIREBASE CONFIG ----------------

#define API_KEY "AIzaSyB9-FYcrAgyAPitLZrJpxyMZs27TEtc9AQ"
#define USER_EMAIL "arnoldeusala76@gmail.com"
#define USER_PASSWORD "Astrlogo@19"

#define DATABASE_URL "https://arnold-28517-default-rtdb.europe-west1.firebasedatabase.app"

// ---------------- HARDWARE PINS ----------------

#define DHT_PIN 4
#define DHT_TYPE DHT11

#define LED1_PIN 25
#define LED2_PIN 26
#define PIR_PIN 27

// Direct LEDs: HIGH = ON, LOW = OFF
#define LED_ON HIGH
#define LED_OFF LOW

// ---------------- WIFI MANAGER ----------------

#define AP_NAME "Arnold ESP32"

Preferences preferences;
WebServer server(80);
DHT dht(DHT_PIN, DHT_TYPE);

String savedSSID = "";
String savedPassword = "";

bool webServerStarted = false;
bool wifiPortalMode = false;

// ---------------- FIREBASE ----------------

WiFiClientSecure ssl_client;

using AsyncClient = AsyncClientClass;
AsyncClient aClient(ssl_client);

UserAuth user_auth(
  API_KEY,
  USER_EMAIL,
  USER_PASSWORD,
  3000
);

FirebaseApp app;
RealtimeDatabase Database;

bool firebaseInitialized = false;

// ---------------- SENSOR VALUES ----------------

float temperature = 0;
float humidity = 0;

// ---------------- PIR VARIABLES ----------------

bool motionDetected = false;
bool pirReady = false;
bool pirCandidate = false;

unsigned long pirWarmupStart = 0;
unsigned long pirCandidateStart = 0;

const unsigned long PIR_WARMUP_TIME = 20000;
const unsigned long PIR_STABLE_TIME = 200;

// ---------------- LED VARIABLES ----------------

// Manual commands from Firebase
bool manualLED1 = false;
bool manualLED2 = false;

// Actual output states
bool actualLED1 = false;
bool actualLED2 = false;

// Firebase status tracking
bool previousLED1Status = false;
bool previousLED2Status = false;

bool led1StatusUploaded = false;
bool led2StatusUploaded = false;

bool motionStatusUploaded = false;

// ---------------- TIMERS ----------------

unsigned long lastSensorUpload = 0;
unsigned long lastFirebaseCheck = 0;

const unsigned long SENSOR_INTERVAL = 10000;
const unsigned long FIREBASE_INTERVAL = 1000;

// =====================================================
// CONTENT TYPE
// =====================================================

String getContentType(String filename) {
  if (filename.endsWith(".html")) return "text/html";
  if (filename.endsWith(".css")) return "text/css";
  if (filename.endsWith(".js")) return "application/javascript";
  if (filename.endsWith(".json")) return "application/json";
  if (filename.endsWith(".png")) return "image/png";
  if (filename.endsWith(".jpg")) return "image/jpeg";
  if (filename.endsWith(".ico")) return "image/x-icon";

  return "text/plain";
}

// =====================================================
// SERVE LITTLEFS FILES
// =====================================================

void serveFile(String path) {
  if (path == "/") {
    path = "/index.html";
  }

  if (!LittleFS.exists(path)) {
    server.send(
      404,
      "text/plain",
      "File not found: " + path
    );
    return;
  }

  File file = LittleFS.open(path, "r");

  if (!file) {
    server.send(
      500,
      "text/plain",
      "Unable to open file."
    );
    return;
  }

  server.streamFile(file, getContentType(path));
  file.close();
}

// =====================================================
// WIFI SAVE HANDLER
// =====================================================

void saveWiFiCredentials() {
  String newSSID = server.arg("ssid");
  String newPassword = server.arg("password");

  newSSID.trim();

  if (newSSID.length() == 0) {
    server.send(
      400,
      "text/plain",
      "WiFi name cannot be empty."
    );
    return;
  }

  Serial.println();
  Serial.println("[WIFI MANAGER] Saving WiFi credentials...");

  preferences.begin("arnold-wifi", false);
  preferences.putString("ssid", newSSID);
  preferences.putString("password", newPassword);
  preferences.end();

  server.send(
    200,
    "text/html",
    "<!DOCTYPE html>"
    "<html><head>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>WiFi Saved</title>"
    "</head><body style='font-family:Arial;text-align:center;padding:30px'>"
    "<h2>WiFi Saved Successfully!</h2>"
    "<p>Arnold ESP32 is restarting.</p>"
    "<p>Please wait and check the Serial Monitor.</p>"
    "</body></html>"
  );

  Serial.println("[WIFI MANAGER] Credentials saved.");
  Serial.println("[SYSTEM] Restarting ESP32...");

  delay(2000);
  ESP.restart();
}

// =====================================================
// WEB SERVER ROUTES
// =====================================================

void setupWebServer() {
  if (webServerStarted) return;

  // Main dashboard
  server.on("/", HTTP_GET, []() {
    if (wifiPortalMode) {
      serveFile("/wifi.html");
    } else {
      serveFile("/index.html");
    }
  });

  server.on("/index.html", HTTP_GET, []() {
    serveFile("/index.html");
  });

  server.on("/style.css", HTTP_GET, []() {
    serveFile("/style.css");
  });

  server.on("/app.js", HTTP_GET, []() {
    serveFile("/app.js");
  });

  // WiFi Manager page
  server.on("/change-wifi", HTTP_GET, []() {
    serveFile("/wifi.html");
  });

  server.on("/wifi.html", HTTP_GET, []() {
    serveFile("/wifi.html");
  });

  // Save WiFi credentials
  server.on("/save", HTTP_POST, saveWiFiCredentials);

  // Current LED and PIR status
  server.on("/led-status", HTTP_GET, []() {
    String json = "{";

    json += "\"motionDetected\":";
    json += motionDetected ? "true" : "false";

    json += ",\"LED1\":";
    json += actualLED1 ? "true" : "false";

    json += ",\"LED2\":";
    json += actualLED2 ? "true" : "false";

    json += "}";

    server.send(200, "application/json", json);
  });

  server.on("/favicon.ico", HTTP_GET, []() {
    server.send(204, "text/plain", "");
  });

  server.onNotFound([]() {
    String path = server.uri();

    if (LittleFS.exists(path)) {
      serveFile(path);
    } else {
      server.send(404, "text/plain", "Page not found.");
    }
  });

  server.begin();
  webServerStarted = true;

  Serial.println("[WEB SERVER] Started.");
}

// =====================================================
// START WIFI MANAGER ACCESS POINT
// =====================================================

void startWiFiPortal() {
  wifiPortalMode = true;

  WiFi.disconnect(true);
  WiFi.mode(WIFI_AP);

  bool apStarted = WiFi.softAP(AP_NAME);

  Serial.println();
  Serial.println("====================================");
  Serial.println("[WIFI MANAGER] ACCESS POINT MODE");
  Serial.println("====================================");

  if (apStarted) {
    Serial.println("[WIFI MANAGER] AP started.");
    Serial.print("[WIFI MANAGER] WiFi name: ");
    Serial.println(AP_NAME);

    Serial.print("[WIFI MANAGER] Open browser: http://");
    Serial.println(WiFi.softAPIP());
  } else {
    Serial.println("[WIFI MANAGER] AP start failed.");
  }

  setupWebServer();
}

// =====================================================
// CONNECT TO SAVED WIFI
// =====================================================

bool connectToSavedWiFi() {
  preferences.begin("arnold-wifi", true);

  savedSSID = preferences.getString("ssid", "");
  savedPassword = preferences.getString("password", "");

  preferences.end();

  if (savedSSID.length() == 0) {
    Serial.println("[WIFI] No saved WiFi credentials.");
    return false;
  }

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);

  WiFi.begin(
    savedSSID.c_str(),
    savedPassword.c_str()
  );

  Serial.println();
  Serial.print("[WIFI] Connecting to: ");
  Serial.println(savedSSID);

  unsigned long startAttempt = millis();

  while (
    WiFi.status() != WL_CONNECTED &&
    millis() - startAttempt < 20000
  ) {
    delay(500);
    Serial.print(".");
  }

  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("[WIFI] Connected successfully!");

    Serial.print("[WIFI] ESP32 IP Address: ");
    Serial.println(WiFi.localIP());

    return true;
  }

  Serial.println("[WIFI] Connection failed.");
  return false;
}

// =====================================================
// FIREBASE INITIALIZATION
// =====================================================

void initializeFirebase() {
  if (firebaseInitialized) return;
  if (WiFi.status() != WL_CONNECTED) return;

  ssl_client.setInsecure();

  Serial.println();
  Serial.println("[FIREBASE] Initializing authentication...");

  initializeApp(
    aClient,
    app,
    getAuth(user_auth)
  );

  app.getApp<RealtimeDatabase>(Database);
  Database.url(DATABASE_URL);

  firebaseInitialized = true;

  Serial.println("[FIREBASE] Initialization submitted.");
}

// =====================================================
// FIREBASE BOOLEAN WRITE
// =====================================================

bool writeFirebaseBool(String path, bool value) {
  if (!app.ready()) return false;

  bool result = Database.set<bool>(
    aClient,
    path,
    value
  );

  if (result) {
    Serial.print("[FIREBASE WRITE] ");
    Serial.print(path);
    Serial.print(" = ");
    Serial.println(value ? "true" : "false");

    return true;
  }

  Serial.print("[FIREBASE WRITE ERROR] ");
  Serial.print(path);
  Serial.print(" | ");
  Serial.println(aClient.lastError().message());

  return false;
}

// =====================================================
// FIREBASE BOOLEAN READ
// =====================================================

bool readFirebaseBool(String path, bool &value) {
  if (!app.ready()) return false;

  bool result = Database.get<bool>(
    aClient,
    path
  );

  if (aClient.lastError().code() != 0) {
    Serial.print("[FIREBASE READ ERROR] ");
    Serial.print(path);
    Serial.print(" | ");
    Serial.println(aClient.lastError().message());

    return false;
  }

  value = result;
  return true;
}

// =====================================================
// APPLY LED OUTPUTS
// =====================================================

void applyLedOutputs() {
  // Kapag may motion, parehong LED ay ON.
  // Kapag walang motion, independent ang manual controls.

  actualLED1 = motionDetected || manualLED1;
  actualLED2 = motionDetected || manualLED2;

  digitalWrite(
    LED1_PIN,
    actualLED1 ? LED_ON : LED_OFF
  );

  digitalWrite(
    LED2_PIN,
    actualLED2 ? LED_ON : LED_OFF
  );

  if (!app.ready()) return;

  // Upload actual LED 1 status
  if (
    !led1StatusUploaded ||
    previousLED1Status != actualLED1
  ) {
    if (
      writeFirebaseBool(
        "/LED_Status/LED1",
        actualLED1
      )
    ) {
      previousLED1Status = actualLED1;
      led1StatusUploaded = true;
    }
  }

  // Upload actual LED 2 status
  if (
    !led2StatusUploaded ||
    previousLED2Status != actualLED2
  ) {
    if (
      writeFirebaseBool(
        "/LED_Status/LED2",
        actualLED2
      )
    ) {
      previousLED2Status = actualLED2;
      led2StatusUploaded = true;
    }
  }
}

// =====================================================
// PIR MOTION SENSOR
// =====================================================

void checkMotionSensor() {
  unsigned long now = millis();

  // PIR warm-up period
  if (!pirReady) {
    motionDetected = false;
    applyLedOutputs();

    if (now - pirWarmupStart < PIR_WARMUP_TIME) {
      return;
    }

    pirReady = true;

    pirCandidate = digitalRead(PIR_PIN) == HIGH;
    pirCandidateStart = now;

    Serial.println();
    Serial.println("[PIR] Warm-up complete.");
    Serial.println("[PIR] Monitoring motion...");

    return;
  }

  bool currentReading = digitalRead(PIR_PIN) == HIGH;

  // Check if sensor reading changes
  if (currentReading != pirCandidate) {
    pirCandidate = currentReading;
    pirCandidateStart = now;
  }

  // Accept stable sensor reading
  if (
    now - pirCandidateStart >= PIR_STABLE_TIME &&
    motionDetected != pirCandidate
  ) {
    motionDetected = pirCandidate;

    Serial.println();

    if (motionDetected) {
      Serial.println("[PIR] MOTION DETECTED!");
    } else {
      Serial.println("[PIR] NO MOTION.");
    }

    if (app.ready()) {
      if (
        writeFirebaseBool(
          "/Motion_Status/detected",
          motionDetected
        )
      ) {
        motionStatusUploaded = true;
      }
    }

    applyLedOutputs();
  }
}

// =====================================================
// FIREBASE MANUAL LED COMMANDS
// =====================================================

void checkFirebaseLedCommands() {
  if (!app.ready()) return;

  bool receivedLED1;
  bool receivedLED2;

  bool led1Read = readFirebaseBool(
    "/LED_Control/LED1",
    receivedLED1
  );

  bool led2Read = readFirebaseBool(
    "/LED_Control/LED2",
    receivedLED2
  );

  bool changed = false;

  if (led1Read && receivedLED1 != manualLED1) {
    manualLED1 = receivedLED1;
    changed = true;

    Serial.print("[MANUAL LED1] ");
    Serial.println(manualLED1 ? "ON" : "OFF");
  }

  if (led2Read && receivedLED2 != manualLED2) {
    manualLED2 = receivedLED2;
    changed = true;

    Serial.print("[MANUAL LED2] ");
    Serial.println(manualLED2 ? "ON" : "OFF");
  }

  if (changed) {
    applyLedOutputs();
  }
}

// =====================================================
// GET PHILIPPINE DATE AND TIME
// =====================================================

bool isValidTime(time_t epoch) {
  return epoch >= 1704067200;
}

String getDateTimePath() {
  time_t now = time(nullptr);

  if (!isValidTime(now)) {
    Serial.println("[TIME] Waiting for valid NTP time.");
    return "";
  }

  struct tm timeinfo;
  localtime_r(&now, &timeinfo);

  char dateBuffer[12];
  char timeBuffer[12];

  strftime(
    dateBuffer,
    sizeof(dateBuffer),
    "%Y-%m-%d",
    &timeinfo
  );

  strftime(
    timeBuffer,
    sizeof(timeBuffer),
    "%H:%M:%S",
    &timeinfo
  );

  return String(dateBuffer) + "/" + String(timeBuffer);
}

// =====================================================
// UPLOAD DHT11 DATA TO FIREBASE
// =====================================================

void uploadToFirebase() {
  if (!app.ready()) return;

  float newHumidity = dht.readHumidity();
  float newTemperature = dht.readTemperature();

  if (
    isnan(newHumidity) ||
    isnan(newTemperature)
  ) {
    Serial.println("[DHT11] Failed to read sensor.");
    return;
  }

  humidity = newHumidity;
  temperature = newTemperature;

  String dateTimePath = getDateTimePath();

  if (dateTimePath.length() == 0) return;

  String firebasePath =
    "/ESP32_Data/" + dateTimePath;

  String json =
    "{\"temperature\":" +
    String(temperature, 2) +
    ",\"humidity\":" +
    String(humidity, 2) +
    "}";

  bool result = Database.set<object_t>(
    aClient,
    firebasePath,
    object_t(json)
  );

  if (result) {
    Serial.println();
    Serial.println("[FIREBASE] Sensor data uploaded.");

    Serial.print("Temperature: ");
    Serial.println(temperature);

    Serial.print("Humidity: ");
    Serial.println(humidity);

    Serial.print("Path: ");
    Serial.println(firebasePath);
  } else {
    Serial.print("[FIREBASE] Sensor upload failed: ");
    Serial.println(aClient.lastError().message());
  }
}

// =====================================================
// SETUP
// =====================================================

void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println();
  Serial.println("====================================");
  Serial.println("       ARNOLD ACTIVITY 7");
  Serial.println(" ESP32 + DHT11 + PIR + TWO LEDs");
  Serial.println(" FIREBASE + WIFI MANAGER");
  Serial.println("====================================");

  // Initialize hardware
  pinMode(PIR_PIN, INPUT);

  pinMode(LED1_PIN, OUTPUT);
  pinMode(LED2_PIN, OUTPUT);

  digitalWrite(LED1_PIN, LED_OFF);
  digitalWrite(LED2_PIN, LED_OFF);

  dht.begin();

  Serial.println("[DHT11] Initialized.");
  Serial.println("[LED] LED 1 and LED 2 initialized OFF.");
  Serial.println("[PIR] Sensor initialized.");

  // Initialize LittleFS
  if (!LittleFS.begin(true)) {
    Serial.println("[LITTLEFS] Mount failed.");
  } else {
    Serial.println("[LITTLEFS] Mounted successfully.");

    Serial.println(
      LittleFS.exists("/index.html")
        ? "[LITTLEFS] index.html FOUND"
        : "[LITTLEFS] index.html MISSING"
    );

    Serial.println(
      LittleFS.exists("/style.css")
        ? "[LITTLEFS] style.css FOUND"
        : "[LITTLEFS] style.css MISSING"
    );

    Serial.println(
      LittleFS.exists("/app.js")
        ? "[LITTLEFS] app.js FOUND"
        : "[LITTLEFS] app.js MISSING"
    );

    Serial.println(
      LittleFS.exists("/wifi.html")
        ? "[LITTLEFS] wifi.html FOUND"
        : "[LITTLEFS] wifi.html MISSING"
    );
  }

  // Start PIR warm-up timer
  pirWarmupStart = millis();
  pirReady = false;
  motionDetected = false;

  // Connect to saved WiFi
  bool wifiConnected = connectToSavedWiFi();

  if (wifiConnected) {
    wifiPortalMode = false;

    setupWebServer();

    // Philippine Time UTC+8
    configTime(
      8 * 3600,
      0,
      "pool.ntp.org",
      "time.google.com"
    );

    Serial.println("[TIME] Philippine Time configured.");

    initializeFirebase();
  } else {
    startWiFiPortal();
  }

  Serial.println("[SYSTEM] Setup complete.");
}

// =====================================================
// MAIN LOOP
// =====================================================

void loop() {
  // Handle website and WiFi Manager requests
  server.handleClient();

  // Firebase tasks
  if (WiFi.status() == WL_CONNECTED) {
    if (!firebaseInitialized) {
      initializeFirebase();
    }

    if (firebaseInitialized) {
      app.loop();
    }
  }

  // Continuously monitor PIR
  checkMotionSensor();

  // Firebase tasks only after authentication
  if (app.ready()) {
    unsigned long currentMillis = millis();

    // Read manual LED commands every second
    if (
      currentMillis - lastFirebaseCheck >=
      FIREBASE_INTERVAL
    ) {
      lastFirebaseCheck = currentMillis;

      checkFirebaseLedCommands();

      // Upload initial PIR status once authenticated
      if (!motionStatusUploaded) {
        if (
          writeFirebaseBool(
            "/Motion_Status/detected",
            motionDetected
          )
        ) {
          motionStatusUploaded = true;
        }
      }
    }

    // Upload DHT11 readings every 10 seconds
    if (
      currentMillis - lastSensorUpload >=
      SENSOR_INTERVAL
    ) {
      lastSensorUpload = currentMillis;
      uploadToFirebase();
    }
  }

  delay(10);
}
