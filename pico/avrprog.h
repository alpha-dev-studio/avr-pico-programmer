#pragma once

#include <pico/stdlib.h>

// ---------------------------------------------------------------------------
// Target device: ATmega328P (the ATmega328 and ATmega328PB are also accepted,
// they have the same flash size, page size and serial programming instructions).
// See the "Serial Downloading" section of the ATmega328P datasheet.
// ---------------------------------------------------------------------------

// Flash size in bytes (16K words).
#define AVR_FLASH_SIZE_BYTES 32768u

// Flash page size. The ATmega328P has 256 pages of 64 words (128 bytes).
#define AVR_PAGE_SIZE_WORDS 64u
#define AVR_PAGE_SIZE_BYTES (AVR_PAGE_SIZE_WORDS * 2u)

// Device signature bytes (read with the "Read Signature Byte" instruction).
#define AVR_SIGNATURE_0 0x1E // Manufacturer (Atmel/Microchip).
#define AVR_SIGNATURE_1 0x95 // 32KB flash.
#define AVR_SIGNATURE_2_ATMEGA328P  0x0F
#define AVR_SIGNATURE_2_ATMEGA328   0x14
#define AVR_SIGNATURE_2_ATMEGA328PB 0x16

// Initialises the SPI interface bridge to the microcontroller.
// This also pulls RESET low, which holds the microcontroller in reset.
void avr_spi_init();

// Releases the microcontroller: RESET and all the SPI pins go back to high impedance inputs so the
// target starts running its program and nothing on the Pico side fights with the target's own pins.
// Call this when programming is finished (or has failed).
void avr_release();

// Causes the microcontroller to perform a reset sequence by pulsing the RESET pin.
void avr_reset();

// Sends a Programming Enable command to enter memory programming mode.
// Returns a boolean indicating the microcontrollers acknowledgement through a satisfactory echo.
// "If the 0x53 did not echo back, give RESET a positive pulse and issue a new Programming Enable command"
// - this is retried a few times automatically before giving up.
bool avr_enter_programming_mode();

// Writes the high fuse byte (e.g. 0xDE to enable boot reset vector).
bool avr_write_high_fuse(uint8_t fuse_value);

// Reads the 3 device signature bytes into signature[0..2] (ATmega328P = 1E 95 0F).
void avr_read_signature(uint8_t* signature);

// Returns true if the signature belongs to a supported device (ATmega328P/328/328PB).
bool avr_signature_supported(const uint8_t* signature);

// Polls the RDY/BSY flag until the microcontroller has finished its current erase/write operation.
// Returns false if it is still busy after timeout_ms.
bool avr_wait_until_ready(uint32_t timeout_ms);

// Erases the program memory as well as the EEPROM.
// This operation must be performed before programming of new data.
// This operation is destructive to the underlying flash storage and can only be done a limited amount of times (usually ~10,000 times).
// Returns false if the microcontroller does not finish the erase in time.
bool avr_erase_memory();

// Performs a write to the AVR program memory temporary buffer.
// Addresses are per-word, 0 = first 2 bytes, 1 = 3rd and 4th byte (little endian).
// Only the position inside the page matters here (0-63), the page itself is chosen by avr_flash_program_memory.
// Combined 16-bit uint version.
void avr_write_temporary_buffer_16(uint16_t word_address, uint16_t data);

// Performs a write to the AVR program memory temporary buffer.
// Addresses are per-word, 0 = first 2 bytes, 1 = 3rd and 4th byte (little endian).
// Only the position inside the page matters here (0-63), the page itself is chosen by avr_flash_program_memory.
// Separate data byte version.
void avr_write_temporary_buffer(uint16_t word_address, uint8_t low_byte, uint8_t high_byte);

// Flashes the data from the temporary buffer to the program memory at the specified address.
// Addresses are per-word, 0 = first 2 bytes, 1 = 3rd and 4th byte (little endian).
// The address must be the first word of a page (a multiple of 64).
// Returns false if the microcontroller does not finish the write in time.
bool avr_flash_program_memory(uint16_t word_address);

// Performs a read on the AVR program memory at the specified address.
// Addresses are per-word, 0 = first 2 bytes, 1 = 3rd and 4th byte (little endian).
// Low byte only version.
uint8_t avr_read_program_memory_low_byte(uint16_t word_address);

// Performs a read on the AVR program memory at the specified address.
// Addresses are per-word, 0 = first 2 bytes, 1 = 3rd and 4th byte (little endian).
// High byte only version.
uint8_t avr_read_program_memory_high_byte(uint16_t word_address);

// Performs a read on the AVR program memory at the specified address.
// Addresses are per-word, 0 = first 2 bytes, 1 = 3rd and 4th byte (little endian).
uint16_t avr_read_program_memory(uint16_t word_address);

// Writes a specified amount of words directly from a buffer onto the AVR controllers temporary buffer.
// The maximum supported words depends on the specific AVR controller/page size used, for the ATmega328P it is 64 words (128 bytes).
void avr_write_temporary_buffer_page(uint16_t* data, size_t data_len);

// Verifies and compares the values on the program memory to the expected_data buffer and returns a boolean indicating result (true = matches).
// This should be done after each page is flashed onto the controller as writes can be often unreliable and fail, so that the operation can be retried.
bool avr_verify_program_memory_page(uint16_t page_address_start, uint16_t* expected_data, size_t data_len);
