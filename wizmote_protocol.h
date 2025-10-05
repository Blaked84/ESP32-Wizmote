// ---------- WizMote Protocol Decoder ----------
// WizMote uses ESP-NOW to send button press events
// Protocol reference: https://github.com/jesserockz/wizmote-esphome
//
// Packet structure (minimum 7 bytes):
// [0]    program   : 0x91 (ON button) or 0x81 (other buttons)
// [1-4]  sequence  : 32-bit sequence number (anti-duplicate)
// [5]    unknown   : Unknown byte
// [6]    button    : Button code
// [7+]   optional  : Additional data

#ifndef WIZMOTE_PROTOCOL_H
#define WIZMOTE_PROTOCOL_H

#include <Arduino.h>

// ---------- Protocol Constants ----------
#define WIZMOTE_MIN_PACKET_LEN  7
#define WIZMOTE_BUTTON_POS      6
#define WIZMOTE_PROGRAM_ON      0x91
#define WIZMOTE_PROGRAM_OTHER   0x81

// WizMote button codes (common values)
#define WIZMOTE_BUTTON_OFF      2
#define WIZMOTE_BUTTON_NIGHT    3
#define WIZMOTE_BUTTON_ONE      1
#define WIZMOTE_BUTTON_DIM_DOWN 8
#define WIZMOTE_BUTTON_DIM_UP   9
#define WIZMOTE_BUTTON_DEV1     16
#define WIZMOTE_BUTTON_DEV2     17
#define WIZMOTE_BUTTON_DEV3     18
#define WIZMOTE_BUTTON_DEV4     19

// ---------- Protocol Functions ----------

/**
 * Parse WizMote packet and extract button code
 *
 * @param data Raw ESP-NOW payload
 * @param len Payload length
 * @param button Output: extracted button code
 * @return true if valid WizMote packet, false otherwise
 */
bool parseWizMoteButton(const uint8_t* data, int len, uint8_t* button) {
  // Validate minimum length
  if (len < WIZMOTE_MIN_PACKET_LEN) {
    Serial.println("WizMote: Invalid payload length");
    return false;
  }

  // Validate program byte (0x91 or 0x81)
  if (data[0] != WIZMOTE_PROGRAM_ON && data[0] != WIZMOTE_PROGRAM_OTHER) {
    Serial.println("WizMote: Invalid program byte");
    return false;
  }

  // Extract button code from fixed position (byte 6)
  *button = data[WIZMOTE_BUTTON_POS];
  return true;
}

/**
 * Print WizMote payload in hexadecimal format for debugging
 *
 * @param data Raw ESP-NOW payload
 * @param len Payload length
 */
void printWizMotePayload(const uint8_t* data, int len) {
  Serial.print("WizMote payload: ");
  for (int i = 0; i < len; i++) {
    Serial.printf("%02X ", data[i]);
  }

  // Extract and display button if valid
  if (len >= WIZMOTE_MIN_PACKET_LEN) {
    Serial.printf("→ button=%d", data[WIZMOTE_BUTTON_POS]);
  }
  Serial.println();
}

/**
 * Get sequence number from WizMote packet (for deduplication)
 *
 * @param data Raw ESP-NOW payload
 * @return 32-bit sequence number (bytes 1-4)
 */
uint32_t getWizMoteSequence(const uint8_t* data) {
  return (data[1] << 24) | (data[2] << 16) | (data[3] << 8) | data[4];
}

#endif
