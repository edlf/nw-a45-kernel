// SPDX-License-Identifier: GPL-2.0-only
/*
 * The CXD3778GF's companion microcontroller in the Sony NW-A45
 *
 * An NXP MKL17Z32 next to the codec ("UCON" in Sony's sources) serves the
 * noise-cancelling headphones: it watches the noise-cancelling loop for
 * feedback, takes the ambient-sound level and can be handed the codec's
 * bus. It runs from power-on, and Sony's kernel sent it to deep sleep at
 * boot whenever noise cancelling was not in use. Nothing here uses noise
 * cancelling, so all this does is the same: put it to sleep at boot,
 * and again after a system sleep, in case it was woken meanwhile.
 */

#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/pm.h>

#define UCON_FW_MAJOR	0xf6
#define UCON_FW_MINOR	0xf7
#define UCON_CONTROL	0xfb
#define UCON_CONTROL_DEEP_SLEEP	0x01

/*
 * Any access wakes it again (it answers its address from its stop mode
 * and then reads as running, 0x07), so it is told once and then left
 * alone: never read back, as Sony's driver never did.
 */
static int ucon_sleep(struct i2c_client *client)
{
	return i2c_smbus_write_byte_data(client, UCON_CONTROL,
					 UCON_CONTROL_DEEP_SLEEP);
}

static int ucon_probe(struct i2c_client *client)
{
	int major, minor, ret;

	major = i2c_smbus_read_byte_data(client, UCON_FW_MAJOR);
	minor = i2c_smbus_read_byte_data(client, UCON_FW_MINOR);
	if (major < 0 || minor < 0)
		return dev_err_probe(&client->dev, major < 0 ? major : minor,
				     "no answer\n");

	ret = ucon_sleep(client);
	if (ret)
		return dev_err_probe(&client->dev, ret,
				     "failed to enter deep sleep\n");
	dev_info(&client->dev, "firmware %02x.%02x, sent to deep sleep\n",
		 major, minor);
	return 0;
}

static int ucon_resume(struct device *dev)
{
	int ret = ucon_sleep(to_i2c_client(dev));

	if (ret)
		dev_warn(dev, "failed to enter deep sleep: %d\n", ret);
	return 0;
}

static DEFINE_SIMPLE_DEV_PM_OPS(ucon_pm_ops, NULL, ucon_resume);

static const struct of_device_id ucon_of_match[] = {
	{ .compatible = "sony,cxd3778gf-ucon" },
	{ }
};
MODULE_DEVICE_TABLE(of, ucon_of_match);

static const struct i2c_device_id ucon_id[] = {
	{ "cxd3778gf-ucon" },
	{ }
};
MODULE_DEVICE_TABLE(i2c, ucon_id);

static struct i2c_driver ucon_driver = {
	.driver = {
		.name = "cxd3778gf-ucon",
		.of_match_table = ucon_of_match,
		.pm = pm_sleep_ptr(&ucon_pm_ops),
	},
	.probe = ucon_probe,
	.id_table = ucon_id,
};
module_i2c_driver(ucon_driver);

MODULE_DESCRIPTION("Deep sleep for the CXD3778GF's companion microcontroller");
MODULE_LICENSE("GPL");
