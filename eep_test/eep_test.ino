/*
   EEPROM Read

   Reads the value of each byte of the EEPROM and prints it
   to the computer.
   This example code is in the public domain.
*/

#include <EEPROM.h>

// start reading from the first byte (address 0) of the EEPROM
int address = 0;
byte value;

typedef union {
  uint8_t u8[4];
  float f;
} eep32_t;

eep32_t read, write;

void setup() {
  // initialize serial and wait for port to open:
  Serial.begin(115200);
  EEPROM.begin(512);

  write.f = 123.456;
  EEPROM.write(0x40, write.u8[0]);
  EEPROM.write(0x41, write.u8[1]);
  EEPROM.write(0x42, write.u8[2]);
  EEPROM.write(0x43, write.u8[3]);

  if (EEPROM.commit()) {
    Serial.println("EEPROM successfully committed");
  } else {
    Serial.println("ERROR! EEPROM commit failed");
  }



  read.u8[0] = EEPROM.read(0x40);
  read.u8[1] = EEPROM.read(0x41);
  read.u8[2] = EEPROM.read(0x42);
  read.u8[3] = EEPROM.read(0x43);

  Serial.print("EEPROM read: ");
  Serial.println(read.f, 3);


  value = EEPROM.read(address);

}


void loop() {
  // read a byte from the current address of the EEPROM






  Serial.print(address);
  Serial.print("\t");
  Serial.print(value, DEC);
  Serial.println();

  // advance to the next address of the EEPROM
  address = address + 1;

  // there are only 512 bytes of EEPROM, from 0 to 511, so if we're
  // on address 512, wrap around to address 0
  if (address == 512) { address = 0; }

  delay(500);
}
