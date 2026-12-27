// SPDX-License-Identifier: GPL-2.0
/*
 * Minimal WMI helper for Lenovo LOQ 15AHP10 (R8CN26WW) GZFD WMAB
 * (GUID 92549549-4BDE-4F06-AC04-CE8BF898DBAA):
 *   - method 0x05 (GFAN): read current 10-point fan table
 *   - method 0x06 (SFAN): upload 10-point hardware fan table (EC CMRD=1)
 *
 * Notice: SFAN indexes Local0[(idx + 2)] in DSDT; indices are strictly
 * validated to [1..10] so every table lookup stays in bounds.
 */

#include <linux/acpi.h>
#include <linux/device.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/wmi.h>

#define LENOVO_GZFD_WMAB_GUID	"92549549-4BDE-4F06-AC04-CE8BF898DBAA"
#define LENOVO_GZFD_WMAE_GUID	"DC2A8805-3A8C-41BA-A6F7-092E0089CD3B"
#define WMAB_METHOD_GFAN	0x05
#define WMAB_METHOD_SFAN	0x06
#define WMAE_METHOD_GET		0x11
#define WMAE_METHOD_SET		0x12
#define SFAN_BUF_SIZE		0x34	/* 52 bytes per DSDT Method(SFAN) */
#define FAN_POINTS		10

struct lenovo_sfan_data {
	struct wmi_device *wdev;
	struct mutex lock;
};

static ssize_t fan_table_show(struct device *dev,
			      struct device_attribute *attr, char *buf)
{
	struct lenovo_sfan_data *data = dev_get_drvdata(dev);
	u8 req[2] = { 0, 0 };
	struct acpi_buffer in = { sizeof(req), req };
	struct acpi_buffer out = { ACPI_ALLOCATE_BUFFER, NULL };
	union acpi_object *obj;
	acpi_status status;
	ssize_t len = 0;

	mutex_lock(&data->lock);
	status = wmidev_evaluate_method(data->wdev, 0, WMAB_METHOD_GFAN,
					&in, &out);
	mutex_unlock(&data->lock);

	if (ACPI_FAILURE(status))
		return -EIO;

	obj = out.pointer;
	if (!obj)
		return -ENODATA;

	if (obj->type == ACPI_TYPE_BUFFER && obj->buffer.pointer &&
	    obj->buffer.length > 0) {
		u32 i;

		for (i = 0; i < obj->buffer.length && len < PAGE_SIZE - 4; i++)
			len += sysfs_emit_at(buf, len, "%02x%s",
					     obj->buffer.pointer[i],
					     i + 1 < obj->buffer.length ? " " : "\n");
	} else if (obj->type == ACPI_TYPE_INTEGER) {
		len = sysfs_emit(buf, "0x%llx\n", obj->integer.value);
	} else {
		len = sysfs_emit(buf, "type=%u\n", obj->type);
	}

	kfree(obj);
	return len;
}

static ssize_t set_fan_table_store(struct device *dev,
				   struct device_attribute *attr,
				   const char *buf, size_t count)
{
	struct lenovo_sfan_data *data = dev_get_drvdata(dev);
	unsigned int mode;
	unsigned int pts[FAN_POINTS];
	u8 payload[SFAN_BUF_SIZE];
	struct acpi_buffer in = { sizeof(payload), payload };
	acpi_status status;
	int parsed, i;

	parsed = sscanf(buf, "%u %u %u %u %u %u %u %u %u %u %u",
			&mode,
			&pts[0], &pts[1], &pts[2], &pts[3], &pts[4],
			&pts[5], &pts[6], &pts[7], &pts[8], &pts[9]);
	if (parsed != 11)
		return -EINVAL;

	/* Allowed mode IDs per DSDT Method(SFAN): 1=Quiet, 2=Bal, 3=Perf, 255=Custom */
	if (mode != 1 && mode != 2 && mode != 3 && mode != 255)
		return -EINVAL;

	/* Enforce strict bounds [1..10] matching FNT0/FNT1 RPM table entries */
	for (i = 0; i < FAN_POINTS; i++) {
		if (pts[i] < 1 || pts[i] > 10)
			return -EINVAL;
	}

	memset(payload, 0, sizeof(payload));
	payload[0] = (u8)mode;
	for (i = 0; i < FAN_POINTS; i++) {
		/* F003..F00C are little-endian u16 fields at offsets 6..24 */
		payload[6 + i * 2] = (u8)(pts[i] & 0xFF);
		payload[7 + i * 2] = (u8)((pts[i] >> 8) & 0xFF);
	}

	mutex_lock(&data->lock);
	status = wmidev_evaluate_method(data->wdev, 0, WMAB_METHOD_SFAN,
					&in, NULL);
	mutex_unlock(&data->lock);

	if (ACPI_FAILURE(status)) {
		dev_err(dev, "WMAB SFAN failed: %s\n",
			acpi_format_exception(status));
		return -EIO;
	}

	dev_info(dev, "applied EC fan table mode=%u [%u %u %u %u %u %u %u %u %u %u]\n",
		 mode, pts[0], pts[1], pts[2], pts[3], pts[4],
		 pts[5], pts[6], pts[7], pts[8], pts[9]);
	return count;
}

static ssize_t full_fan_show(struct device *dev,
			     struct device_attribute *attr, char *buf)
{
	struct lenovo_sfan_data *data = dev_get_drvdata(dev);
	u8 req[4] = { 0x00, 0x00, 0x02, 0x04 }; /* TYP0=0, FEA0=2 (FFON), DEV0=4 */
	struct acpi_buffer in = { sizeof(req), req };
	struct acpi_buffer out = { ACPI_ALLOCATE_BUFFER, NULL };
	union acpi_object *obj;
	acpi_status status;
	ssize_t ret;

	mutex_lock(&data->lock);
	status = wmi_evaluate_method(LENOVO_GZFD_WMAE_GUID, 0, WMAE_METHOD_GET,
				     &in, &out);
	mutex_unlock(&data->lock);

	if (ACPI_FAILURE(status))
		return -EIO;

	obj = out.pointer;
	if (!obj)
		return -ENODATA;

	if (obj->type == ACPI_TYPE_INTEGER)
		ret = sysfs_emit(buf, "%llu\n", obj->integer.value);
	else
		ret = -EPROTO;

	kfree(obj);
	return ret;
}

static ssize_t full_fan_store(struct device *dev,
			      struct device_attribute *attr,
			      const char *buf, size_t count)
{
	struct lenovo_sfan_data *data = dev_get_drvdata(dev);
	bool enable;
	u8 payload[8] = { 0x00, 0x00, 0x02, 0x04, 0x00, 0x00, 0x00, 0x00 };
	struct acpi_buffer in = { sizeof(payload), payload };
	acpi_status status;
	int err;

	err = kstrtobool(buf, &enable);
	if (err)
		return err;

	payload[4] = enable ? 1 : 0;

	mutex_lock(&data->lock);
	status = wmi_evaluate_method(LENOVO_GZFD_WMAE_GUID, 0, WMAE_METHOD_SET,
				     &in, NULL);
	mutex_unlock(&data->lock);

	if (ACPI_FAILURE(status)) {
		dev_err(dev, "WMAE FFON set failed: %s\n",
			acpi_format_exception(status));
		return -EIO;
	}

	dev_info(dev, "set EC full_fan (FFON)=%u\n", enable ? 1 : 0);
	return count;
}

static DEVICE_ATTR_RO(fan_table);
static DEVICE_ATTR_WO(set_fan_table);
static DEVICE_ATTR_RW(full_fan);

static struct attribute *lenovo_sfan_attrs[] = {
	&dev_attr_fan_table.attr,
	&dev_attr_set_fan_table.attr,
	&dev_attr_full_fan.attr,
	NULL
};
ATTRIBUTE_GROUPS(lenovo_sfan);

static int lenovo_sfan_probe(struct wmi_device *wdev, const void *context)
{
	struct lenovo_sfan_data *data;

	data = devm_kzalloc(&wdev->dev, sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	data->wdev = wdev;
	mutex_init(&data->lock);
	dev_set_drvdata(&wdev->dev, data);

	return 0;
}

static const struct wmi_device_id lenovo_sfan_id_table[] = {
	{ LENOVO_GZFD_WMAB_GUID, NULL },
	{ }
};
MODULE_DEVICE_TABLE(wmi, lenovo_sfan_id_table);

static struct wmi_driver lenovo_sfan_driver = {
	.driver = {
		.name = "lenovo-sfan-wmi",
		.dev_groups = lenovo_sfan_groups,
	},
	.id_table = lenovo_sfan_id_table,
	.probe = lenovo_sfan_probe,
};
module_wmi_driver(lenovo_sfan_driver);

MODULE_AUTHOR("kavyanshjoshi-debug");
MODULE_DESCRIPTION("Lenovo LOQ GZFD WMAB hardware fan-table WMI helper");
MODULE_LICENSE("GPL");
