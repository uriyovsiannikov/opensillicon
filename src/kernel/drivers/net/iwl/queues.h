#ifndef IWL_QUEUES_H
#define IWL_QUEUES_H

#include "kernel/dma.h"

#define IWL_RX_COUNT 256U
#define IWL_CMD_COUNT 128U
#define IWL_RX_BYTES 4096U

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

/* Each ring and index area begins on a separate page. */
struct iwl_queue_memory {
	struct iwl_rx_desc free_rx[IWL_RX_COUNT];
	_Alignas(4096) struct iwl_rx_done used_rx[IWL_RX_COUNT];
	_Alignas(4096) uint16_t rx_head;
	_Alignas(4096) uint8_t commands[IWL_CMD_COUNT][256];
	_Alignas(4096) uint8_t data[IWL_RX_COUNT][IWL_RX_BYTES];
};

struct iwl_queues {
	struct dma_buffer buffer;
	struct iwl_queue_memory *cpu;
	uint64_t base;
};

bool iwl_queues_init(struct iwl_queues *q);
bool iwl_queues_release(struct iwl_queues *q);

enum iwl_alive_result {
	IWL_ALIVE_PENDING, IWL_ALIVE_OK, IWL_ALIVE_ERROR, IWL_ALIVE_INVALID
};

struct iwl_alive {
	uint32_t major, minor;
	bool rfkill;
};

/* Inspect a CPU-owned snapshot before the first RX ring wrap. */
enum iwl_alive_result iwl_find_alive(const struct iwl_queues *q,
    uint8_t version, struct iwl_alive *alive);
#endif
