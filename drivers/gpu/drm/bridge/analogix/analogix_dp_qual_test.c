#include "analogix_dp_core.h"
#include "analogix_dp_reg.h"
#include "analogix_dp_qual_test.h"

/* ANALOGIX_DP_LN0_LINK_TRAINING_CTL */
#define DRIVE_CURRENT_SET_MASK		(0x3 << 0)
#define DRIVE_CURRENT_SET_SHIFT		(0)

int analogix_dp_get_training_pattern(struct analogix_dp_device *dp)
{
	int reg;
	
	reg = readl(dp->reg_base + ANALOGIX_DP_TRAINING_PTN_SET);
	reg = (reg & LINK_QUAL_PATTERN_SET_MASK) | (reg & SW_TRAINING_PATTERN_SET_MASK);

	switch (reg) {
	case LINK_QUAL_PATTERN_SET_PRBS7:
		return PRBS7;

	case LINK_QUAL_PATTERN_SET_D10_2:
		return D10_2;

	case SW_TRAINING_PATTERN_SET_PTN1:
		return TRAINING_PTN1;

	case SW_TRAINING_PATTERN_SET_PTN2:
		return TRAINING_PTN2;

	default:
		return INT_MAX;
	}
}

#define ANALOGIX_DP_LANE_QUAL_TEST_OPS(_x)					\
int analogix_dp_get_lane##_x##_pre_emphasis(struct analogix_dp_device *dp)	\
{										\
	u32 reg;								\
										\
	reg = readl(dp->reg_base + ANALOGIX_DP_LN##_x##_LINK_TRAINING_CTL);	\
	reg &= PRE_EMPHASIS_SET_MASK;						\
	reg = reg >> PRE_EMPHASIS_SET_SHIFT;					\
										\
	return reg;								\
}										\
										\
void analogix_dp_set_lane##_x##_drive_current(struct analogix_dp_device *dp,	\
					 u32 level)				\
{										\
	u32 reg;								\
										\
	reg = readl(dp->reg_base + ANALOGIX_DP_LN##_x##_LINK_TRAINING_CTL);	\
	reg &= ~DRIVE_CURRENT_SET_MASK;						\
	reg |= level << DRIVE_CURRENT_SET_SHIFT;				\
	writel(reg, dp->reg_base + ANALOGIX_DP_LN##_x##_LINK_TRAINING_CTL);	\
}										\
										\
int analogix_dp_get_lane##_x##_drive_current(struct analogix_dp_device *dp)	\
{										\
	u32 reg;								\
										\
	reg = readl(dp->reg_base + ANALOGIX_DP_LN##_x##_LINK_TRAINING_CTL);	\
	reg &= DRIVE_CURRENT_SET_MASK;						\
	reg = reg >> DRIVE_CURRENT_SET_SHIFT;					\
										\
	return reg;								\
}										\
											\
static ssize_t										\
analogix_dp_ln##_x##_drive_current_show(struct device *dev, struct device_attribute *attr,	\
				char *buf)						\
{											\
	int drive_current;								\
	struct analogix_dp_device *dp = dev_get_drvdata(dev);				\
											\
	drive_current = analogix_dp_get_lane##_x##_drive_current(dp);			\
	return sprintf(buf, "%d\n", drive_current);					\
}											\
											\
static ssize_t										\
analogix_dp_ln##_x##_drive_current_store(struct device *dev, struct device_attribute *attr,	\
				const char *buf, size_t count)				\
{											\
	unsigned long  drive_current;							\
	struct analogix_dp_device *analogix_dp = dev_get_drvdata(dev);			\
											\
	if (kstrtoul(buf, 10, &drive_current))						\
		return -EINVAL;								\
											\
	analogix_dp_set_lane##_x##_drive_current(analogix_dp, drive_current);		\
	return count;									\
											\
}											\
											\
static ssize_t										\
analogix_dp_ln##_x##_pre_emphasis_show(struct device *dev, struct device_attribute *attr,	\
				char *buf)						\
{											\
	int pre_emphasis;								\
	struct analogix_dp_device *analogix_dp = dev_get_drvdata(dev);			\
											\
	pre_emphasis = analogix_dp_get_lane##_x##_pre_emphasis(analogix_dp);			\
											\
	return sprintf(buf, "%d\n", pre_emphasis);					\
}											\
											\
static ssize_t										\
analogix_dp_ln##_x##_pre_emphasis_store(struct device *dev, struct device_attribute *attr,	\
				const char *buf, size_t count)				\
{											\
	unsigned long  pre_emphasis;							\
	struct analogix_dp_device *analogix_dp = dev_get_drvdata(dev);			\
											\
	if (kstrtoul(buf, 10, &pre_emphasis))						\
		return -EINVAL;								\
											\
	analogix_dp_set_lane##_x##_pre_emphasis(analogix_dp, pre_emphasis);			\
	return count;									\
}

ANALOGIX_DP_LANE_QUAL_TEST_OPS(0);
ANALOGIX_DP_LANE_QUAL_TEST_OPS(1);
ANALOGIX_DP_LANE_QUAL_TEST_OPS(2);
ANALOGIX_DP_LANE_QUAL_TEST_OPS(3);

static ssize_t
analogix_dp_pattern_show(struct device *dev, struct device_attribute *attr, char *buf)

{
	int pattern;
	struct analogix_dp_device *analogix_dp = dev_get_drvdata(dev);

	pattern = analogix_dp_get_training_pattern(analogix_dp);

	return sprintf(buf, "%d\n", pattern);
}

static ssize_t
analogix_dp_pattern_store(struct device *dev, struct device_attribute *attr,
				const char *buf, size_t count)
{
	unsigned long  pattern;
	struct analogix_dp_device *analogix_dp = dev_get_drvdata(dev);

	if (kstrtoul(buf, 10, &pattern))
		return -EINVAL;

	analogix_dp_set_training_pattern(analogix_dp, pattern);
	return count;
}

static ssize_t
analogix_dp_bandwidth_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	int bandwidth;
	struct analogix_dp_device *analogix_dp = dev_get_drvdata(dev);

	analogix_dp_get_link_bandwidth(analogix_dp, &bandwidth);

	return sprintf(buf, "%d\n", bandwidth);
}

static ssize_t
analogix_dp_bandwidth_store(struct device *dev, struct device_attribute *attr,
				const char *buf, size_t count)
{
	unsigned long  bandwidth;
	struct analogix_dp_device *analogix_dp = dev_get_drvdata(dev);

	if (kstrtoul(buf, 10, &bandwidth))
		return -EINVAL;

	analogix_dp_set_link_bandwidth(analogix_dp, bandwidth);

	return count;
}

static DEVICE_ATTR(analogix_dp_pattern, 0644,
		   analogix_dp_pattern_show, analogix_dp_pattern_store);
static DEVICE_ATTR(analogix_dp_bandwidth, 0644,
		   analogix_dp_bandwidth_show, analogix_dp_bandwidth_store);

static DEVICE_ATTR(analogix_dp_ln0_drive_current, 0644,
		   analogix_dp_ln0_drive_current_show, analogix_dp_ln0_drive_current_store);
static DEVICE_ATTR(analogix_dp_ln0_pre_emphasis, 0644,
		   analogix_dp_ln0_pre_emphasis_show, analogix_dp_ln0_pre_emphasis_store);

static DEVICE_ATTR(analogix_dp_ln1_drive_current, 0644,
		   analogix_dp_ln1_drive_current_show, analogix_dp_ln1_drive_current_store);
static DEVICE_ATTR(analogix_dp_ln1_pre_emphasis, 0644,
		   analogix_dp_ln1_pre_emphasis_show, analogix_dp_ln1_pre_emphasis_store);

static DEVICE_ATTR(analogix_dp_ln2_drive_current, 0644,
		   analogix_dp_ln2_drive_current_show, analogix_dp_ln2_drive_current_store);
static DEVICE_ATTR(analogix_dp_ln2_pre_emphasis, 0644,
		   analogix_dp_ln2_pre_emphasis_show, analogix_dp_ln2_pre_emphasis_store);

static DEVICE_ATTR(analogix_dp_ln3_drive_current, 0644,
		   analogix_dp_ln3_drive_current_show, analogix_dp_ln3_drive_current_store);
static DEVICE_ATTR(analogix_dp_ln3_pre_emphasis, 0644,
		   analogix_dp_ln3_pre_emphasis_show, analogix_dp_ln3_pre_emphasis_store);

static struct attribute *analogix_dp_attributes[] = {
	&dev_attr_analogix_dp_pattern.attr,
	&dev_attr_analogix_dp_ln0_drive_current.attr,
	&dev_attr_analogix_dp_ln0_pre_emphasis.attr,
	&dev_attr_analogix_dp_ln1_drive_current.attr,
	&dev_attr_analogix_dp_ln1_pre_emphasis.attr,
	&dev_attr_analogix_dp_ln2_drive_current.attr,
	&dev_attr_analogix_dp_ln2_pre_emphasis.attr,
	&dev_attr_analogix_dp_ln3_drive_current.attr,
	&dev_attr_analogix_dp_ln3_pre_emphasis.attr,
	&dev_attr_analogix_dp_bandwidth.attr,
	NULL,
};

const struct attribute_group analogix_dp_attr_group = {
	.attrs = analogix_dp_attributes,
};

