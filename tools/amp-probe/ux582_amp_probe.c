// SPDX-License-Identifier: GPL-2.0
/*
 * One-shot, read-only test for the ASUS UX582ZM right speaker amp (CS35L41 #1).
 * Reads the chip ID register (DEVID, expect 0x00035a40) under several chip-select
 * wirings and prints the results to the kernel log. Writes nothing to the amps.
 * The module refuses to stay loaded (returns -EAGAIN), so no rmmod is needed.
 */
#include <linux/module.h>
#include <linux/spi/spi.h>
#include <linux/gpio/consumer.h>
#include <linux/gpio.h>
#include <linux/delay.h>

/* which ACPI pin to drive as the select line (0x131 = GpioIo[1], 23 = GpioIo[0]) */
static int pin = 0x131;
module_param(pin, int, 0444);
#define CS_GPIO		(512 + pin)
#define RESET_GPIO	(512 + 0x17)	/* ACPI GpioIo[0] of SPK1, shared amp reset */

/* do_reset=1 also pulses the amps' reset line (left speaker then needs a reboot) */
static int do_reset;
module_param(do_reset, int, 0444);

static int read_devid(struct spi_device *spi, u32 *val)
{
	/* one full-duplex transfer: 32-bit addr (read flag), 16-bit pad, 32-bit value */
	u8 tx[10] = { 0x80, 0, 0, 0 };
	u8 rx[10] = { 0 };
	struct spi_transfer t = { .tx_buf = tx, .rx_buf = rx, .len = sizeof(tx) };
	struct spi_message m;
	int ret;

	spi_message_init_with_transfers(&m, &t, 1);
	ret = spi_sync_locked(spi, &m);
	*val = (rx[6] << 24) | (rx[7] << 16) | (rx[8] << 8) | rx[9];
	pr_info("ux582probe:    raw %*ph\n", 10, rx);
	return ret;
}

struct test { const char *name; int dev; int cs; int gpio_level; u32 hz; };

static const struct test tests[] = {
	{ "A amp0 sanity: native CS0, GPIO high",	0, 0, 1, 0 },
	{ "B GPIO low only (stock driver idea)",	1, 3, 0, 0 },
	{ "C native CS1, GPIO high",			1, 1, 1, 0 },
	{ "D native CS1, GPIO low",			1, 1, 0, 0 },
	{ "E native CS0, GPIO low (mux idea)",		1, 0, 0, 0 },
	{ "F GPIO high only (active-high CS)",		1, 3, 1, 0 },
	{ "G native CS2, GPIO high",			1, 2, 1, 0 },
	{ "H native CS2, GPIO low",			1, 2, 0, 0 },
	{ "B1 GPIO low only @1MHz",			1, 3, 0, 1000000 },
	{ "D1 native CS1, GPIO low @1MHz",		1, 1, 0, 1000000 },
	{ "E1 native CS0, GPIO low @1MHz",		1, 0, 0, 1000000 },
	{ "A2 amp0 again (control)",			0, 0, 1, 0 },
};

static struct spi_device *find_amp(int idx)
{
	char name[64];
	struct device *d;

	snprintf(name, sizeof(name), "spi0-CSC3551:00-cs35l41-hda.%d", idx);
	d = bus_find_device_by_name(&spi_bus_type, NULL, name);
	return d ? to_spi_device(d) : NULL;
}

static int __init probe_init(void)
{
	struct spi_device *amp[2];
	struct spi_controller *ctlr;
	struct gpio_desc *g, *rst;
	int p;
	struct gpio_desc *saved_gpiod;
	u8 saved_cs;
	u32 saved_flags;
	bool requested;
	int i, r, ret;
	u32 v;

	amp[0] = find_amp(0);
	amp[1] = find_amp(1);
	if (!amp[0] || !amp[1]) {
		pr_err("ux582probe: amp devices not found\n");
		goto out;
	}
	if (amp[1]->dev.driver) {
		pr_err("ux582probe: amp 1 has a driver bound, not touching it\n");
		goto out;
	}

	requested = !gpio_request(CS_GPIO, "ux582probe");
	g = gpio_to_desc(CS_GPIO);
	rst = gpio_to_desc(RESET_GPIO);	/* owned by the amp 0 driver; we only pulse it */
	pr_info("ux582probe: gpio %d requested=%d level-now=%d\n", CS_GPIO, requested,
		gpiod_get_raw_value_cansleep(g));

	ctlr = amp[1]->controller;
	saved_cs = spi_get_chipselect(amp[1], 0);
	saved_gpiod = spi_get_csgpiod(amp[1], 0);
	saved_flags = ctlr->flags;
	pr_info("ux582probe: amp1 acpi chip_select=%u ctlr num_cs=%u flags=0x%x mode=0x%x speed=%u\n",
		saved_cs, ctlr->num_chipselect, saved_flags, amp[1]->mode, amp[1]->max_speed_hz);

	spi_bus_lock(ctlr);
	ctlr->flags &= ~SPI_CONTROLLER_GPIO_SS;
	spi_set_csgpiod(amp[1], 0, NULL);

	for (p = 0; p < (do_reset ? 3 : 1); p++) {
		if (p > 0) {
			/* pulse the shared amp reset with the select GPIO held high (p=1) or low (p=2) */
			int lvl = (p == 1) ? 1 : 0;

			pr_info("ux582probe: ---- reset pulse with GPIO %s ----\n", lvl ? "high" : "low");
			gpiod_set_raw_value_cansleep(g, lvl);
			msleep(2);
			gpiod_set_raw_value_cansleep(rst, 0);
			msleep(5);
			gpiod_set_raw_value_cansleep(rst, 1);
			msleep(5);
			gpiod_set_raw_value_cansleep(g, 1);
			msleep(2);
		}
		for (i = 0; i < ARRAY_SIZE(tests); i++) {
			struct spi_device *s = amp[tests[i].dev];

			if (tests[i].dev == 1)
				spi_set_chipselect(s, 0, tests[i].cs);
			s->max_speed_hz = tests[i].hz ? tests[i].hz : 4000000;
			for (r = 0; r < 3; r++) {
				gpiod_set_raw_value_cansleep(g, tests[i].gpio_level);
				udelay(20);
				ret = read_devid(s, &v);
				gpiod_set_raw_value_cansleep(g, 1);
				pr_info("ux582probe: %-40s try %d: ret=%d DEVID=0x%08x%s\n",
					tests[i].name, r, ret, v, v == 0x35a40 ? "  <== OK" : "");
			}
		}
	}

	/* restore */
	amp[1]->max_speed_hz = 4000000;
	spi_set_chipselect(amp[1], 0, saved_cs);
	spi_set_csgpiod(amp[1], 0, NULL);	/* probe already released it */
	(void)saved_gpiod;
	ctlr->flags = saved_flags;
	gpiod_set_raw_value_cansleep(g, 1);
	spi_bus_unlock(ctlr);
	if (requested)
		gpio_free(CS_GPIO);
out:
	if (amp[0])
		put_device(&amp[0]->dev);
	if (amp[1])
		put_device(&amp[1]->dev);
	return -EAGAIN;
}

module_init(probe_init);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("UX582ZM right amp chip-select probe (read-only)");
