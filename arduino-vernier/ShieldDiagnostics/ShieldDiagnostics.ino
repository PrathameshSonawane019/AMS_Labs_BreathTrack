#include <Arduino.h>

// Temporary diagnostic for the SparkFun Vernier shield on an ATmega328P
// RedBoard. Leave its other sensor sockets empty during this check.
constexpr uint8_t muxLsb = 10;
constexpr uint8_t muxMsb = 11;
constexpr uint8_t shieldButton = 12;
constexpr uint8_t shieldLed = 13;

uint16_t readInternalAdc(uint8_t channel) {
  const uint8_t savedMux = ADMUX;
  ADMUX = _BV(REFS0) | channel;
  delay(2);
  ADCSRA |= _BV(ADSC);
  while (ADCSRA & _BV(ADSC)) {}
  ADCSRA |= _BV(ADSC);
  while (ADCSRA & _BV(ADSC)) {}
  const uint16_t value = ADC;
  ADMUX = savedMux;
  return value;
}

uint16_t readSettled(uint8_t pin) {
  analogRead(pin);
  return analogRead(pin);
}

uint16_t readAfterDischarge(uint8_t pin) {
  // Pulling these ID lines low is also the normal I2C signalling direction.
  digitalWrite(pin, LOW);
  pinMode(pin, OUTPUT);
  delay(2);
  pinMode(pin, INPUT);
  delay(5);
  return readSettled(pin);
}

void setup() {
  pinMode(muxLsb, OUTPUT);
  pinMode(muxMsb, OUTPUT);
  digitalWrite(muxMsb, LOW);
  pinMode(shieldButton, INPUT_PULLUP);
  pinMode(shieldLed, OUTPUT);
  analogReference(DEFAULT);
  Serial.begin(115200);
  Serial.println(F("SHIELD,ms,bandgap_adc,ground_adc,button,port1_vres,port1_id,port2_vres,port2_id,a0,a2"));
}

void loop() {
  static uint32_t nextReportMs = 0;
  const uint32_t nowMs = millis();
  digitalWrite(shieldLed, (nowMs / 500) % 2);
  if (static_cast<int32_t>(nowMs - nextReportMs) < 0) return;
  nextReportMs = nowMs + 250;

  const uint16_t bandgap = readInternalAdc(14);
  const uint16_t ground = readInternalAdc(15);
  uint16_t reference[2];
  uint16_t identity[2];
  for (uint8_t port = 0; port < 2; ++port) {
    digitalWrite(muxLsb, port);
    delay(2);
    reference[port] = readAfterDischarge(A4);
    identity[port] = readAfterDischarge(A5);
  }
  Serial.print(F("SHIELD,"));
  Serial.print(nowMs);
  Serial.print(',');
  Serial.print(bandgap);
  Serial.print(',');
  Serial.print(ground);
  Serial.print(',');
  Serial.print(digitalRead(shieldButton));
  for (uint8_t port = 0; port < 2; ++port) {
    Serial.print(',');
    Serial.print(reference[port]);
    Serial.print(',');
    Serial.print(identity[port]);
  }
  Serial.print(',');
  Serial.print(readSettled(A0));
  Serial.print(',');
  Serial.println(readSettled(A2));
}
