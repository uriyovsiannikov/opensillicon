#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "arch/x86_64/acpi.h"

static void
checksum(uint8_t *table, size_t length)
{
	table[9] = 0;
	uint8_t sum = 0;
	for (size_t i = 0; i < length; i++)
		sum += table[i];
	table[9] = (uint8_t)-sum;
}

int
main(void)
{
	enum { first = 44, io = first + 48 * 16, nmi = io + 12 + 10 };
	uint8_t table[nmi + 12] = { 'A', 'P', 'I', 'C' };
	struct acpi_madt_info info;
	table[4] = sizeof(table) & 255;
	table[5] = sizeof(table) >> 8;
	table[38] = 0xe0;
	table[39] = 0xfe;
	/* Disabled slots and wide hardware IDs must not affect IO routing. */
	for (unsigned i = 0; i < 48; i++) {
		uint8_t *cpu = table + first + i * 16;
		cpu[0] = 9;
		cpu[1] = 16;
		cpu[4] = i;
		cpu[5] = 1;
		cpu[8] = i < 14;
		cpu[12] = i;
	}
	memcpy(table + io, (uint8_t[]){1,12,2,0,0,0,0xc0,0xfe,0,0,0,0}, 12);
	memcpy(table + io + 12, (uint8_t[]){2,10,0,9,9,0,0,0,13,0}, 10);
	memcpy(table + nmi, (uint8_t[]){10,12,13,0,255,255,255,255,1,0,0,0}, 12);
	checksum(table, sizeof(table));
	assert(acpi_parse_madt(table, sizeof(table), &info) == 0);
	assert(info.ioapic_count == 1 && info.ioapics[0].address == 0xfec00000);
	assert(info.override_count == 1 && info.overrides[0].source == 9);
	assert(info.nmi_count == 0); /* Local NMIs do not describe GSI sources. */
	assert(acpi_parse_madt(table, sizeof(table) - 1, &info) < 0);
	table[9]++;
	assert(acpi_parse_madt(table, sizeof(table), &info) < 0);
	/* Unknown padding records keep the outer record stream well formed. */
	table[first + 1] = 14;
	table[first + 14] = 0x80;
	table[first + 15] = 2;
	checksum(table, sizeof(table));
	assert(acpi_parse_madt(table, sizeof(table), &info) < 0);
	table[first + 1] = 16;
	table[nmi + 1] = 10;
	table[nmi + 10] = 0x80;
	table[nmi + 11] = 2;
	checksum(table, sizeof(table));
	assert(acpi_parse_madt(table, sizeof(table), &info) < 0);
}
