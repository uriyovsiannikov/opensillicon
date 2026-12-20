#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "boot.h"
#include "test_memory.h"

static volatile uint32_t *stop_control;
static uint64_t stop_time;
static uint64_t stop_ack_after;
static volatile uint32_t *boot_cause;
static volatile uint32_t *rx_doorbell;
static struct iwl_queue_memory *boot_rx;
static volatile uint32_t *mac_control;

uint64_t
timer_monotonic_ns(void)
{
	stop_time += 1000000;
	if (mac_control) {
		assert((*mac_control & ((1U << 21) | (1U << 6))) ==
		    ((1U << 21) | (1U << 6)));
		*mac_control |= 1U << 20;
	}
	if (stop_control && stop_time >= stop_ack_after) {
		assert(*stop_control & (1U << 29));
		*stop_control |= 1U << 28;
	}
	if (boot_cause && !*boot_cause) {
		assert(!*rx_doorbell);
		*boot_cause = 1;
	} else if (boot_cause && *rx_doorbell) {
		assert(*rx_doorbell == ((512U << 16) | 248U));
		uint8_t *packet = boot_rx->data[0];
		packet[0] = 148;
		packet[4] = 1;
		packet[8] = 0xfe;
		packet[9] = 0xca;
		packet[12] = 100;
		boot_rx->used_rx[0].id = 1;
		boot_rx->rx_head = 1;
	}
	return stop_time;
}

static void
test_prepare(void)
{
	uint32_t bar[IWL_BOOT_BAR_BYTES / 4] = {0x102};
	assert(!iwl_boot_prepare(bar, sizeof(bar)) && bar[0] == 0x102);
	bar[0] = 0x100;
	bar[0x024 / 4] = UINT32_MAX;
	assert(!iwl_boot_prepare(bar, sizeof(bar)) && bar[0] == 0x100);
	bar[0x024 / 4] = 0x08000000;
	assert(!iwl_boot_prepare(bar, sizeof(bar) - 4));
	assert(!iwl_boot_prepare(bar, sizeof(bar)));
	assert(!bar[0x118 / 4] && !bar[0x120 / 4] && !(bar[0] & 2));
	mac_control = &bar[0x024 / 4];
	assert(iwl_boot_prepare(bar, sizeof(bar)));
	assert(bar[0] == ((1U << 22) | 0x100));
	assert(bar[0x088 / 4] == (1U << 5));
	assert(bar[0x008 / 4] == UINT32_MAX && bar[0x00c / 4] == 0);
	assert(bar[0x010 / 4] == UINT32_MAX);
	assert(*mac_control & 0x08000000);
	mac_control = NULL;
}

static uint64_t
read64(const uint8_t *p)
{
	uint64_t value;
	memcpy(&value, p, sizeof(value));
	return value;
}

static void
test_context(const struct iwl_stage *stage)
{
	struct iwl_queues queues = {0};
	struct iwl_context ctx = {0};
	assert(!iwl_context_init(&ctx, 0x461, stage, &queues));
	fail_at = 5;
	assert(iwl_queues_init(&queues));
	assert(!iwl_context_init(&ctx, 0x461, stage, &queues));
	fail_at = 6;
	assert(iwl_context_init(&ctx, 0x461, stage, &queues));
	const uint8_t *c = memory + ctx.address;
	assert(read64(c + 8) == ctx.address + 8192);
	assert(read64(c + 16) == queues.base + 8192);
	assert(read64(c + 24) == ctx.address + 10240);
	assert(read64(c + 32) == ctx.address + 11264);
	assert(read64(c + 52) == queues.base + 12288);
	assert(read64(c + 60) == queues.base + 4096);
	assert(c[68] == 4 && c[70] == 8);
	assert(read64(c + 88) == ctx.address + 4096);
	assert(read64(c + 96) == 1660);
	const uint8_t *s = c + 4096;
	assert(s[0] == 0x61 && s[1] == 4 && s[4] == 0xaf && s[5] == 1);
	assert(read64(s + 8) == 0xf0000);
	assert(read64(s + 48) == queues.base);
	assert(!memcmp(s + 124, &stage->map, sizeof(stage->map)));
	struct iwl_boot boot = {0};
	uint32_t bar[0x464 / 4] = {0x100};
	struct iwl_alive alive;
	assert(iwl_boot_wait_alive(&boot, bar, sizeof(bar), 7, &alive) == IWL_ALIVE_INVALID);
	assert(!iwl_boot_kick(&boot, bar, 0x128, stage, &queues, &ctx));
	struct iwl_context stale = ctx;
	stale.buffer.generation++;
	assert(!iwl_boot_kick(&boot, bar, sizeof(bar), stage, &queues, &stale));
	assert(!boot.owned && bar[0] == 0x100 && !bar[0x118 / 4]);
	assert(iwl_boot_kick(&boot, bar, sizeof(bar), stage, &queues, &ctx));
	assert(boot.owned == 6 && bar[0] == 0x102);
	assert(bar[0x118 / 4] == ctx.address && !bar[0x11c / 4]);
	assert(bar[0x120 / 4] == stage->iml_address && !bar[0x124 / 4]);
	assert(bar[0x128 / 4] == stage->iml_size);
	assert(!iwl_boot_kick(&boot, bar, sizeof(bar), stage, &queues, &ctx));
	assert(!iwl_context_release(&ctx) && !iwl_queues_release(&queues));
	assert(iwl_boot_wait_alive(&boot, bar, sizeof(bar), 7, &alive) == IWL_ALIVE_TIMEOUT);
	assert(!bar[0x460 / 4] && boot.owned == 6);
	bar[0x008 / 4] = (1U << 29) | 1U;
	assert(iwl_boot_wait_alive(&boot, bar, sizeof(bar), 7, &alive) == IWL_ALIVE_ERROR);
	assert(!bar[0x460 / 4] && boot.owned == 6);
	bar[0x008 / 4] = 0;
	boot_cause = &bar[0x008 / 4];
	rx_doorbell = &bar[0x460 / 4];
	boot_rx = queues.cpu;
	assert(iwl_boot_wait_alive(&boot, bar, sizeof(bar), 7, &alive) == IWL_ALIVE_OK);
	assert(alive.major == 100 && boot.owned == 6);
	boot_cause = NULL;
	for (unsigned int i = 0; i < boot.owned; i++) {
		struct dma_buffer_info info;
		assert(!dma_buffer_query(boot.buffers[i], &info));
	}
	assert(!iwl_boot_stop(&boot, bar, 0x24) && boot.owned == 6);
	bar[0x24 / 4] = UINT32_MAX;
	assert(!iwl_boot_stop(&boot, bar, sizeof(bar)) && boot.owned == 6);
	bar[0x24 / 4] = 0x100;
	assert(!iwl_boot_stop(&boot, bar, sizeof(bar)) && boot.owned == 6);
	assert(bar[0x24 / 4] == ((1U << 29) | 0x100));
	assert(!iwl_queues_release(&queues));

	stop_control = &bar[0x24 / 4];
	stop_ack_after = stop_time + 4000000;
	assert(iwl_boot_stop(&boot, bar, sizeof(bar)) && !boot.owned);
	assert(stop_time >= stop_ack_after + 10000000);
	stop_control = NULL;
	assert(iwl_context_release(&ctx) && iwl_queues_release(&queues));
	assert(live == 4);
}

int
main(int argc, char **argv)
{
	assert(argc == 2);
	FILE *f = fopen(argv[1], "rb");
	assert(f && fseek(f, 0, SEEK_END) == 0);
	long length = ftell(f);
	assert(length > 0);
	rewind(f);
	uint8_t *image = malloc(length);
	assert(image && fread(image, 1, length, f) == (size_t)length);
	fclose(f);
	struct iwl_firmware fw;
	struct iwl_stage stage = {0};
	assert(iwl_parse_firmware(image, length, &fw));
	assert(!iwl_stage_prepare(&stage, &fw));
	struct dma_boot_contract contract = {
		.requested_revision_honored = true,
		.loaded_base_revision = DMA_REQUIRED_LIMINE_BASE_REVISION
	};
	assert(dma_init(&contract));
	for (fail_at = 0; fail_at < 4; fail_at++) {
		assert(!iwl_stage_prepare(&stage, &fw));
		assert(live == fail_at && iwl_stage_release(&stage));
		assert(!live && next == 4096);
	}
	assert(iwl_stage_prepare(&stage, &fw) && live == 4);
	test_prepare();
	assert(!iwl_stage_prepare(&stage, &fw));
	assert(stage.iml_size == fw.iml_size);
	assert(!memcmp(memory + stage.iml_address, fw.iml, fw.iml_size));
	const uint64_t *maps[] = { stage.map.lmac, stage.map.umac, stage.map.paging };
	for (unsigned int r = 0; r < IWL_REGION_COUNT; r++) {
		for (unsigned int i = 0; i < fw.count[r]; i++) {
			const struct iwl_section *s = &fw.sections[r][i];
			uint64_t addr = maps[r][i];
			assert(addr && addr % 4096 == 0 && addr + 32768 <= next);
			assert(!memcmp(memory + addr, s->data, s->size));
			for (size_t j = s->size; j < 32768; j++)
				assert(!memory[addr + j]);
		}
		for (unsigned int i = fw.count[r]; i < 64; i++)
			assert(!maps[r][i]);
	}
	printf("IML %u bytes, DMA %zu bytes in %u allocations\n",
	    stage.iml_size, next - 4096, live);
	test_context(&stage);
	assert(iwl_stage_release(&stage) && !live && !stage.iml_address);
	free(image);
}
