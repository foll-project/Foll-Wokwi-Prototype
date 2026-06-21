#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <Wire.h>
#include <TinyGPS++.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

const int BUZZER_PIN = 13;
const int BUTTON_PIN = 12;
const int SWITCH_PIN = 14;
const int CHARGING_SWITCH_PIN = 15; 

const char* ssid = "Wokwi-GUEST";
const char* password = "";
const char* mqtt_server = "192.168.0.10"; 
const char* topic_sensor = "iot/dispositivo_foll/telerimetria";
const char* topic_power = "foll/devices/1001/power";

// --- NUEVOS TÓPICOS PARA LA CAPA EDGE Y RESPUESTAS ---
const char* topic_edge_fall = "iot/dispositivo_foll/1001/comandos";
const char* topic_cancel = "foll/devices/1001/cancel_events"; // Donde avisamos que el usuario canceló

bool alarmaActiva = false;
bool ultimoEstadoBoton = HIGH;
bool ultimoEstadoPower = HIGH; 
unsigned long tiempoUltimaLectura = 0;
int bateriaSimulada = 100; 

const char* DEVICE_ID_2 = "1001";

Adafruit_MPU6050 mpu;
TinyGPSPlus gps;
HardwareSerial SerialGPS(2); 

WiFiClient espClient;
PubSubClient client(espClient);

void setup_wifi() {
  delay(10);
  Serial.print("\nConectando a WiFi...");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi conectado - IP: " + WiFi.localIP().toString());
}

// --- NUEVA FUNCIÓN CALLBACK: RECIBE EL EVENTO DE CAÍDA DESDE EDGE ---
void callback(char* topic, byte* payload, unsigned int length) {
  Serial.print("Mensaje recibido en el tópico [");
  Serial.print(topic);
  Serial.println("] ");

  // Solo procesamos si el dispositivo está encendido por hardware
  if (digitalRead(SWITCH_PIN) != LOW) return; 

  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, payload, length);

  if (error) {
    Serial.print("Error al parsear JSON: ");
    Serial.println(error.c_str());
    return;
  }

  // Leemos la clave "accion" según la estructura de tu foto
  const char* accion = doc["accion"];

  // Si la clave existe y el valor es "caida", encendemos la alarma
  if (accion != nullptr && String(accion) == "caida") {
    Serial.println("⚠️ ¡ALERTA DE CAÍDA RECIBIDA DESDE BROKER! Activando buzzer...");
    alarmaActiva = true;
    tone(BUZZER_PIN, 1000); // Enciende el buzzer a 1kHz
  }
}

// --- FUNCIÓN PARA NOTIFICAR AL BROKER LA CANCELACIÓN ---
void publicarCancelacionUsuario() {
  JsonDocument doc;
  doc["device_id"] = 1001;
  doc["is_fall"] = false;
  doc["ai_confidence_score"] = 0.0;
  doc["latitude"] = gps.location.isValid() ? gps.location.lat() : 0.0;
  doc["longitude"] = gps.location.isValid() ? gps.location.lng() : 0.0;
  doc["is_cancelled_by_user"] = true;
  doc["timestamp"] = "2026-06-20T23:50:00.000000Z"; // Timestamp simulado
  doc["fall_type_id"] = 0;

  char buffer[256];
  serializeJson(doc, buffer);
  if (client.publish(topic_cancel, buffer)) {
    Serial.println(">> Evento enviado: Caída CANCELADA por el usuario.");
  }
}

void reconnect() {
  while (!client.connected()) {
    Serial.print("Intentando conexión MQTT...");
    String clientId = "FollClient-";
    clientId += String(random(0xffff), HEX);
    
    if (client.connect(clientId.c_str())) {
      Serial.println("¡Conectado al Broker!");
      // CRITICAL: Nos suscribimos al tópico de eventos de la capa Edge al conectar
      client.subscribe(topic_edge_fall);
      Serial.printf("Suscrito a: %s\n", topic_edge_fall);
    } else {
      Serial.print("falló, rc=");
      Serial.println(client.state());
      delay(5000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  SerialGPS.begin(9600, SERIAL_8N1, 16, 17); 

  setup_wifi();
  client.setServer(mqtt_server, 1884);
  client.setBufferSize(512);
  client.setCallback(callback); // Asignamos la función de recepción

  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(SWITCH_PIN, INPUT_PULLUP);
  pinMode(CHARGING_SWITCH_PIN, INPUT_PULLUP); 

  if (!mpu.begin()) {
    Serial.println("¡Error! No se encuentra el MPU6050");
    while (1) delay(10);
  }

  mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
  mpu.setGyroRange(MPU6050_RANGE_500_DEG);
  
  Serial.println("=== Foll App: Monitoreo Activo CAIDA ===");
}

void publicarEstadoPoder(bool is_active) {
  JsonDocument doc;
  doc["device_id"] = 1001; 
  doc["is_active"] = is_active;
  doc["timestamp"] = "2026-06-20T20:00:00Z"; 

  char buffer[128];
  serializeJson(doc, buffer);
  client.publish(topic_power, buffer);
  Serial.printf(">> Alerta Power: Dispositivo %s\n", is_active ? "ON" : "OFF");
}

void publicarTelemetria(float ax, float ay, float az, float gx, float gy, float gz, double lat, double lon, int bat, bool is_charging) {
  JsonDocument doc;
  doc["deviceId"] = DEVICE_ID_2;
  doc["bateria"] = bat;
  doc["is_charging"] = is_charging;
  
  JsonObject acel = doc.createNestedObject("acel");
  acel["x"] = ax;
  acel["y"] = ay;
  acel["z"] = az;

  JsonObject giro = doc.createNestedObject("giro");
  giro["x"] = gx;
  giro["y"] = gy;
  giro["z"] = gz;

  JsonObject loc = doc.createNestedObject("gps");
  loc["lat"] = lat;
  loc["lon"] = lon;

  char buffer[512];
  serializeJson(doc, buffer);
  
  if (client.publish(topic_sensor, buffer)) {
    Serial.println(">> Telemetría enviada a MQTT");
  } else {
    Serial.println("!! Error al enviar telemetría");
  }
}

void loop() {
  if (!client.connected()) reconnect();
  client.loop(); 

  // --- LÓGICA DE ENCENDIDO/APAGADO (SWITCH PRINCIPAL) ---
  bool estadoPowerActual = (digitalRead(SWITCH_PIN) == LOW);

  if (estadoPowerActual != ultimoEstadoPower) {
    if (estadoPowerActual) {
      publicarEstadoPoder(true); 
    } else {
      publicarEstadoPoder(false); 
      noTone(BUZZER_PIN);
      alarmaActiva = false;
    }
    ultimoEstadoPower = estadoPowerActual;
    delay(50); 
  }

  // --- CORE DE EJECUCIÓN (SOLO SI ESTÁ ENCENDIDO) ---
  if (estadoPowerActual) {
    
    bool is_charging = (digitalRead(CHARGING_SWITCH_PIN) == LOW);

    // --- NUEVA LÓGICA DEL BOTÓN: CANCELADOR DE ALARMA ---
    bool estadoActualBoton = digitalRead(BUTTON_PIN);
    if (estadoActualBoton == LOW && ultimoEstadoBoton == HIGH) {
      if (alarmaActiva) {
        noTone(BUZZER_PIN);          // Apaga físicamente el sonido
        alarmaActiva = false;        // Resetea la bandera local
        publicarCancelacionUsuario(); // Envía el JSON de cancelación al broker
      }
      delay(50); // Anti-rebote
    }
    ultimoEstadoBoton = estadoActualBoton;

    // Lectura del GPS
    while (SerialGPS.available() > 0) {
      gps.encode(SerialGPS.read());
    }

    // Reporte periódico (1 segundo)
    if (millis() - tiempoUltimaLectura >= 1000) {
      sensors_event_t a, g, temp;
      mpu.getEvent(&a, &g, &temp);

      if (is_charging) {
        bateriaSimulada += random(1, 4); 
        if (bateriaSimulada > 100) bateriaSimulada = 100; 
      } else {
        bateriaSimulada -= 1; 
        if (bateriaSimulada < 0) bateriaSimulada = 0; 
      }

      publicarTelemetria(
        a.acceleration.x, a.acceleration.y, a.acceleration.z,
        g.gyro.x, g.gyro.y, g.gyro.z,
        gps.location.lat(), gps.location.lng(),
        bateriaSimulada,
        is_charging
      );

      tiempoUltimaLectura = millis(); 
    }
  }
}