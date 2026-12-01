#include <stdio.h>
#include <stdlib.h>
#include <pico/stdlib.h>
#include <hardware/spi.h>
#include "avrprog.h"

// Holds the firmware image which is sent over by the client (the ATmega328P has 32KB of flash).
// Aligned so that it can be read back as 16-bit words.
uint8_t program_code[AVR_FLASH_SIZE_BYTES] __attribute__((aligned(4))) = {};
char input[10] = {0};

// Loads one page into the temporary page buffer of the AVR, flashes it and verifies the result.
static bool program_page(int byte_offset, int total_bytes, uint16_t flash_word_address) {
    for (uint16_t j = 0; j < AVR_PAGE_SIZE_WORDS; j++) {
        int byte_index = byte_offset + (j * 2);

        uint8_t low_byte = 0xFF;
        uint8_t high_byte = 0xFF;

        if (byte_index < total_bytes) {
            low_byte = program_code[byte_index];
            high_byte = program_code[byte_index + 1];
        }

        avr_write_temporary_buffer(flash_word_address + j, low_byte, high_byte);
    }

    if (!avr_flash_program_memory(flash_word_address)) {
        printf("Timed out waiting for the page write to finish!\n");
        return false;
    }

    printf("Verifying flash..\n");

    int words = (total_bytes - byte_offset) / 2;
    if (words > (int)AVR_PAGE_SIZE_WORDS) words = AVR_PAGE_SIZE_WORDS;

    if (!avr_verify_program_memory_page(flash_word_address, (uint16_t*)(program_code + byte_offset), words)) {
        printf("Verification failed! Page has not been flashed correctly..\n");
        return false;
    }

    printf("Page flash successfully verified!\n");
    return true;
}

// Erases the AVR, sets the high fuse for bootloader support, and flashes program_code.
static bool program_device(int code_c, uint32_t start_address) {
    avr_spi_init();
    avr_reset();

    if (!avr_enter_programming_mode()) {
        printf("failed to enter programming mode\n");
        return false;
    }

    printf("Entered programming mode\n");

    uint8_t signature[3];
    avr_read_signature(signature);

    printf("Device signature: %02X %02X %02X\n", signature[0], signature[1], signature[2]);

    if (!avr_signature_supported(signature)) {
        printf("unexpected device signature (expected 1E 95 0F for the ATmega328P) - check the wiring, target power and that the chip is an ATmega328P\n");
        return false;
    }

    if (!avr_erase_memory()) {
        printf("the AVR did not finish erasing in time!\n");
        return false;
    }

    printf("Erased program memory successfully for programming\n");

    // Automatically set the high fuse to 0xDE to enable the bootloader reset vector
    if (!avr_write_high_fuse(0xDE)) {
        printf("Failed to program high fuse!\n");
        return false;
    }

    printf("High fuse set to 0xDE successfully\n");

    uint16_t first_word_address = start_address / 2;
    int pages = (code_c + AVR_PAGE_SIZE_BYTES - 1) / AVR_PAGE_SIZE_BYTES;

    for (int i = 0; i < pages; i++) {
        int page_offset = i * AVR_PAGE_SIZE_BYTES;

        if (page_offset + (int)AVR_PAGE_SIZE_BYTES > code_c) printf("Flashing partial page..\n");
        else printf("Flashing page %d..\n", i);

        if (!program_page(page_offset, code_c, first_word_address + (i * AVR_PAGE_SIZE_WORDS))) return false;
    }

    printf("Verifying overall page flashes..\n");

    if (!avr_verify_program_memory_page(first_word_address, (uint16_t*)program_code, code_c / 2)) {
        printf("Overall page verification failed! Pages have not been flashed correctly..\n");
        return false;
    }

    printf("Overall page flash verification successful! Firmware has been flashed correctly\n");
    return true;
}

int main() {
    stdio_init_all();
    sleep_ms(1000);

    while (true) {
        int code_c = 0;
        int input_c = 0;
        uint32_t start_address = 0;
        bool too_large = false;

        while (true) {
            char c = getchar();

            if (c == '?') {
                printf("READY");
            }

            if (!(c == 13 || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c == ' ')) {
                continue;
            }

            if (c == 13) {
                input[input_c] = 0;
                break;
            }

            if (c != ' ') {
                if (input_c < (int)sizeof(input) - 1) input[input_c++] = c;
                continue;
            }

            if (input_c == 0) continue;

            input[input_c] = 0;
            printf("%s", input);

            if (input[0] == 's' && code_c == 0) {
                start_address = strtoul(input + 1, NULL, 16);
            }
            else if (code_c < (int)sizeof(program_code)) {
                program_code[code_c] = (uint8_t)strtol(input, NULL, 16);
                code_c++;
            }
            else too_large = true;

            input_c = 0;
        }

        if (too_large) {
            printf("\nprogram is larger than the %u bytes of flash on the ATmega328P!\n", (unsigned)AVR_FLASH_SIZE_BYTES);
            printf("FAILED");
            continue;
        }

        if (code_c == 0) {
            printf("no program bytes were received!\n");
            printf("FAILED");
            continue;
        }

        printf("Program length: %d / first & last byte: %hhu %hhu\n", code_c, program_code[0], program_code[code_c - 1]);

        if ((code_c % 2) != 0) {
            printf("program bytes are not a multiple of 2!\n");
            printf("FAILED");
            continue;
        }

        if ((start_address % AVR_PAGE_SIZE_BYTES) != 0) {
            printf("start address 0x%lX is not a multiple of the %u byte page size!\n", (unsigned long)start_address, (unsigned)AVR_PAGE_SIZE_BYTES);
            printf("FAILED");
            continue;
        }

        if (start_address > AVR_FLASH_SIZE_BYTES || (uint32_t)code_c > AVR_FLASH_SIZE_BYTES - start_address) {
            printf("program does not fit: %d bytes at address 0x%lX goes past the end of the %u bytes of flash!\n", code_c, (unsigned long)start_address, (unsigned)AVR_FLASH_SIZE_BYTES);
            printf("FAILED");
            continue;
        }

        printf("Target ATmega328P - flashing %d bytes at flash address 0x%04lX\n", code_c, (unsigned long)start_address);

        bool success = program_device(code_c, start_address);

        avr_release();

        if (!success) {
            printf("FAILED");
            continue;
        }

        printf("Going back to standby mode for future flashes..\n");
        printf("FINISH");
    }

    return 0;
}