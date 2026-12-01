#include "avrprog.h"

#include <pico/stdlib.h>
#include <hardware/spi.h>
#include <stdio.h>

#define mosi_pin 19
#define sck_pin 18
#define miso_pin 20
#define reset_pin 17
#define power_pin 0

// The SPI clock has to be lower than 1/4 of the target's clock (a factory fresh ATmega328P runs from its
// internal 8MHz oscillator divided by 8 = 1MHz, so the limit is 250kHz).
#define avr_spi_baud 200000

uint8_t output_buffer[4] = {0,0,0,0};

void avr_spi_init() {
    // Setup the reset pin.
    gpio_init(reset_pin);
    gpio_set_dir(reset_pin, GPIO_OUT);

    // Setup the SPI pin functions.
    gpio_set_function(mosi_pin, GPIO_FUNC_SPI);
    gpio_set_function(sck_pin, GPIO_FUNC_SPI);
    gpio_set_function(miso_pin, GPIO_FUNC_SPI);

    // Initialise the SPI interface for controller pins.
    spi_init(spi0, avr_spi_baud);
}

void avr_release() {
    spi_deinit(spi0);

    // Put every pin back to a plain input and disable the pulls (the Pico's pads have a pull-down enabled by default,
    // which would otherwise fight with the pull-up on the target's RESET line and keep it in reset).
    const uint pins[] = { mosi_pin, sck_pin, miso_pin, reset_pin };
    for (size_t i = 0; i < sizeof(pins) / sizeof(pins[0]); i++) {
        gpio_init(pins[i]);
        gpio_disable_pulls(pins[i]);
    }
}

void avr_reset() {
    sleep_ms(50);
    gpio_put(reset_pin, 1);
    sleep_ms(50);
    gpio_put(reset_pin, 0);
    sleep_ms(20);
}

bool avr_enter_programming_mode() {
    for (int attempt = 0; attempt < 5; attempt++) {
        // Send the programming enable command.
        uint8_t cmd[4] = {0xAC, 0x53, 0x00, 0x00};
        spi_write_read_blocking(spi0, cmd, output_buffer, 4);

        // If the controller sent an echo of the second byte.
        if (output_buffer[2] == 0x53) return true;

        // No echo, the serial interface is out of sync - give RESET a positive pulse and try again.
        avr_reset();
    }

    return false;
}

void avr_read_signature(uint8_t* signature) {
    for (uint8_t i = 0; i < 3; i++) {
        uint8_t cmd[4] = {0x30, 0x00, i, 0x00};
        spi_write_read_blocking(spi0, cmd, output_buffer, 4);
        signature[i] = output_buffer[3];
    }
}

bool avr_signature_supported(const uint8_t* signature) {
    if (signature[0] != AVR_SIGNATURE_0 || signature[1] != AVR_SIGNATURE_1) return false;

    return signature[2] == AVR_SIGNATURE_2_ATMEGA328P
        || signature[2] == AVR_SIGNATURE_2_ATMEGA328
        || signature[2] == AVR_SIGNATURE_2_ATMEGA328PB;
}

bool avr_wait_until_ready(uint32_t timeout_ms) {
    uint64_t start = time_us_64();

    while (true) {
        // Poll RDY/BSY, bit 0 of the returned byte is 1 while an erase/write operation is still in progress.
        uint8_t cmd[4] = {0xF0, 0x00, 0x00, 0x00};
        spi_write_read_blocking(spi0, cmd, output_buffer, 4);

        if ((output_buffer[3] & 1) == 0) return true;
        if (time_us_64() - start > (uint64_t)timeout_ms * 1000) return false;
    }
}

int erase_c = 0;
bool avr_erase_memory() {
    if (erase_c > 200) {
        printf("the erase operation has been performed more than 200 times in this session!\nto protect the flash from a potential infinite erase loop the program has been halted\n");
        while (true) sleep_ms(100);
    }

    // Send the chip erase command.
    uint8_t cmd[4] = {0xAC, 0x80, 0x00, 0x00};
    spi_write_read_blocking(spi0, cmd, output_buffer, 4);

    // Wait 10ms (the minimum delay after an erase is 9ms), then make sure the controller reports it is done.
    sleep_ms(10);

    erase_c++;

    return avr_wait_until_ready(100);
}

bool avr_write_high_fuse(uint8_t fuse_value) {
    // Send the write high fuse command
    uint8_t cmd[4] = {0xAC, 0xA8, 0x00, fuse_value};
    spi_write_read_blocking(spi0, cmd, output_buffer, 4);

    // Wait for the write cycle to complete
    sleep_ms(10);

    return avr_wait_until_ready(100);
}

void avr_write_temporary_buffer(uint16_t word_address, uint8_t low_byte, uint8_t high_byte) {
    uint8_t addr_msb = word_address >> 8;
    uint8_t addr_lsb = word_address & 0b11111111;

    // Write the low byte.
    uint8_t cmd[4] = {0x40, addr_msb, addr_lsb, low_byte};
    spi_write_read_blocking(spi0, cmd, output_buffer, 4);

    // Write the high byte.
    uint8_t cmd2[4] = {0x48, addr_msb, addr_lsb, high_byte};
    spi_write_read_blocking(spi0, cmd2, output_buffer, 4);
}

void avr_write_temporary_buffer_16(uint16_t word_address, uint16_t word) {
    avr_write_temporary_buffer(word_address, word & 0b11111111, word >> 8);
}

bool avr_flash_program_memory(uint16_t word_address) {
    uint8_t addr_msb = word_address >> 8;
    uint8_t addr_lsb = word_address & 0b11111111;

    // Send the flash command.
    uint8_t cmd[4] = {0x4C, addr_msb, addr_lsb, 0x0};
    spi_write_read_blocking(spi0, cmd, output_buffer, 4);

    // Wait 5ms (the minimum delay after a flash is 4.5ms), then make sure the controller reports it is done.
    sleep_ms(5);

    return avr_wait_until_ready(100);
}

uint8_t avr_read_program_memory_low_byte(uint16_t word_address) {
    uint8_t addr_msb = word_address >> 8;
    uint8_t addr_lsb = word_address & 0b11111111;

    // Send the read command.
    uint8_t cmd[4] = {0x20, addr_msb, addr_lsb, 0x0};
    spi_write_read_blocking(spi0, cmd, output_buffer, 4);

    // Return the read result.
    return output_buffer[3];
}

uint8_t avr_read_program_memory_high_byte(uint16_t word_address) {
    uint8_t addr_msb = word_address >> 8;
    uint8_t addr_lsb = word_address & 0b11111111;

    // Send the read command.
    uint8_t cmd[4] = {0x28, addr_msb, addr_lsb, 0x0};
    spi_write_read_blocking(spi0, cmd, output_buffer, 4);

    // Return the read result.
    return output_buffer[3];
}

uint16_t avr_read_program_memory(uint16_t word_address) {
    uint16_t data;

    // Read the bytes.
    data = avr_read_program_memory_high_byte(word_address);
    data <<= 8;
    data |= avr_read_program_memory_low_byte(word_address);

    // Return the 16 bit data.
    return data;
}

void avr_write_temporary_buffer_page(uint16_t* data, size_t data_len) {
    if (data_len > AVR_PAGE_SIZE_WORDS || data_len == 0) {
        printf("err - data out of bounds (%u/0 / data_len)\n", (unsigned)AVR_PAGE_SIZE_WORDS);
        return;
    }

    for (size_t i = 0; i < data_len; i++) {
        avr_write_temporary_buffer_16(i, data[i]);
    }
}

bool avr_verify_program_memory_page(uint16_t page_address_start, uint16_t* expected_data, size_t data_len) {
    for (size_t i = 0; i < data_len; i++) {
        uint16_t word = avr_read_program_memory(page_address_start + i);
        if (word != expected_data[i]) return false;
    }

    return true;
}
