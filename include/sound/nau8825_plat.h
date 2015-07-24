/*
 * linux/sound/snd_nau8825.h -- Platform data for NAU8825
 *
 * Copyright 2015 Nuvoton Technology Corp.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#ifndef __LINUX_SND_NAU8825_H
#define __LINUX_SND_NAU8825_H

struct nau8825_platform_data {
	unsigned int audio_mclk1;
	unsigned int gpio_irq;
	int naudint_irq;
	int headset_detect;
	int button_press_detect;
};

#endif
