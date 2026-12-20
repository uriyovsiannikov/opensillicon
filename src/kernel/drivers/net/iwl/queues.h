#ifndef IWL_QUEUES_H
#define IWL_QUEUES_H

#include "kernel/dma.h"

#define IWL_RX_COUNT 256U
/* BZ publishes in groups of eight. Leave space so the first batch cannot wrap. */
#define IWL_RX_INITIAL ((IWL_RX_COUNT - 1U) & ~7U)
#define IWL_CMD_COUNT 128U
#define IWL_CMD_QUEUE 0U
#define IWL_CMD_FIRST_TB 20U
#define IWL_RX_BYTES 4096U
#define IWL_LONG_GROUP 1U
#define IWL_ECHO_CMD 3U
#define IWL_ECHO_VALUE 0x12345678U

/* Intel BZ transfer and completion formats, little endian on x86. */
struct iwl_rx_desc {
	uint16_t id;
	uint16_t reserved[3];
	uint64_t address;
};

struct iwl_rx_done {
	uint16_t id;
	uint8_t flags;
	uint8_t reserved;
};

struct iwl_cmd_tb {
	uint16_t length;
	uint64_t address;
} __attribute__((packed));

struct iwl_cmd_desc {
	uint16_t count;
	struct iwl_cmd_tb tb[25];
	uint32_t padding;
} __attribute__((packed));

struct iwl_cmd_header {
	uint8_t opcode, group;
	uint16_t sequence, length;
	uint8_t reserved, version;
};

/* Each ring and index area begins on a separate page. */
struct iwl_queue_memory {
	struct iwl_rx_desc free_rx[IWL_RX_COUNT];
	_Alignas(4096) struct iwl_rx_done used_rx[IWL_RX_COUNT];
	_Alignas(4096) uint16_t rx_head;
	_Alignas(4096) struct iwl_cmd_desc commands[IWL_CMD_COUNT];
	_Alignas(4096) uint8_t data[IWL_RX_COUNT][IWL_RX_BYTES];
	_Alignas(64) uint8_t first_command[64];
};

struct iwl_queues {
	struct dma_buffer buffer;
	struct iwl_queue_memory *cpu;
	uint64_t base;
};

bool iwl_queues_init(struct iwl_queues *q);
bool iwl_queues_release(struct iwl_queues *q);

/* Prepare the first command in CPU-owned DMA memory. One transfer buffer
 * holds the wide header and up to 12 data bytes. */
bool iwl_prepare_first_command(struct iwl_queues *q, uint8_t group,
    uint8_t opcode, uint8_t version, const void *payload, size_t length);

enum iwl_rx_result {
	IWL_RX_PENDING, IWL_RX_OK, IWL_RX_ERROR, IWL_RX_INVALID,
	IWL_RX_TIMEOUT
};

struct iwl_alive {
	uint32_t major, minor;
	bool rfkill;
};

/* Inspect completed descriptors before the first RX ring wrap. */
enum iwl_rx_result iwl_find_alive(const struct iwl_queues *q,
    uint8_t version, struct iwl_alive *alive);

/* For a live queue with only the initial batch published and no recycling. */
enum iwl_rx_result iwl_poll_alive(const struct iwl_queue_memory *q,
    uint8_t version, struct iwl_alive *alive);
enum iwl_rx_result iwl_poll_echo(const struct iwl_queue_memory *q,
    unsigned int first);
#endif
