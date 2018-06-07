qups = [
	# 0
	{
		'pins': [
			(0, 1, 2, 3),
			(17, 18, 19, 20),
			(27, 28, 29, 30),
			(41, 42, 43, 44),
			(89, 90, 91, 92),
			(85, 86, 87, 88),
			(45, 46, 47, 48),
			(93, 94, 95, 96),
		],

		'id_base': 0,
		'irq_base': 601,
		'reg_base': 0x880000,

	},

	# 1
	{
		'pins': [
			(65, 66, 67, 68),
			(6, 7, 4, 5),
			(55, 56, 53, 54),
			(31, 32, 33, 34),
			(49, 50, 51, 52),
			(105, 106, 107, 108),
			(33, 34, 31, 32),
			(81, 82, 83, 84),
		],

		'id_base': 8,
		'irq_base': 353,
		'reg_base': 0xa80000,
	},
]

i2c_template = \
"""			i2c%(global_id)d: i2c@%(reg)x {
				compatible = "qcom,geni-i2c";
				reg = <0x%(reg)x 0x4000>;
				clock-names = "se";
				clocks = <&gcc GCC_QUPV3_WRAP%(qup_num)d_S%(engine_num)d_CLK>;
				pinctrl-names = "default", "sleep";
				pinctrl-0 = <&qup_i2c%(global_id)d_default>;
				pinctrl-1 = <&qup_i2c%(global_id)d_sleep>;
				interrupts = <GIC_SPI %(irq)d IRQ_TYPE_LEVEL_HIGH>;
				#address-cells = <1>;
				#size-cells = <0>;
				status = "disabled";
			};
"""

spi_template = \
"""			spi%(global_id)d: spi@%(reg)x {
				compatible = "qcom,geni-spi";
				reg = <0x%(reg)x 0x4000>;
				clock-names = "se";
				clocks = <&gcc GCC_QUPV3_WRAP%(qup_num)d_S%(engine_num)d_CLK>;
				pinctrl-names = "default", "sleep";
				pinctrl-0 = <&qup_spi%(global_id)d_default>;
				pinctrl-1 = <&qup_spi%(global_id)d_sleep>;
				interrupts = <GIC_SPI %(irq)d IRQ_TYPE_LEVEL_HIGH>;
				#address-cells = <1>;
				#size-cells = <0>;
				status = "disabled";
			};
"""

uart_template = \
"""			uart%(global_id)d: serial@%(reg)x {
				compatible = "qcom,geni-debug-uart";
				reg = <0x%(reg)x 0x4000>;
				clock-names = "se";
				clocks = <&gcc GCC_QUPV3_WRAP%(qup_num)d_S%(engine_num)d_CLK>;
				pinctrl-names = "default", "sleep";
				pinctrl-0 = <&qup_uart%(global_id)d_default>;
				pinctrl-1 = <&qup_uart%(global_id)d_sleep>;
				interrupts = <GIC_SPI %(irq)d IRQ_TYPE_LEVEL_HIGH>;
				status = "disabled";
			};
"""

i2c_pins_template = \
"""			qup_i2c%(global_id)d_default: qup-i2c%(global_id)d-default {
				pinmux {
					pins = "gpio%(pin0)d", "gpio%(pin1)d";
					function = "qup%(global_id)d";
				};
			};

			qup_i2c%(global_id)d_sleep: qup-i2c%(global_id)d-sleep {
				pinmux {
					pins = "gpio%(pin0)d", "gpio%(pin1)d";
					function = "gpio";
				};
			};
"""

spi_pins_template = \
"""			qup_spi%(global_id)d_default: qup-spi%(global_id)d-default {
				pinmux {
					pins = "gpio%(pin0)d", "gpio%(pin1)d", "gpio%(pin2)d", "gpio%(pin3)d";
					function = "qup%(global_id)d";
				};
			};

			qup_spi%(global_id)d_sleep: qup-spi%(global_id)d-sleep {
				pinmux {
					pins = "gpio%(pin0)d", "gpio%(pin1)d", "gpio%(pin2)d", "gpio%(pin3)d";
					function = "gpio";
				};
			};
"""

uart_pins_template = \
"""			qup_uart%(global_id)d_default: qup-uart%(global_id)d-default {
				pinmux {
					pins = "gpio%(pin2)d", "gpio%(pin3)d";
					function = "qup%(global_id)d";
				};
			};

			qup_uart%(global_id)d_sleep: qup-uart%(global_id)d-sleep {
				pinmux {
					pins = "gpio%(pin2)d", "gpio%(pin3)d";
					function = "gpio";
				};
			};
"""

for qup_num, qup in enumerate(qups):
	for engine_num, pins in enumerate(qup['pins']):
		reg = qup['reg_base'] + engine_num * 0x4000
		irq = qup['irq_base'] + engine_num
		global_id = qup['id_base'] + engine_num

		print i2c_template % {
			'qup_num': qup_num,
			'engine_num': engine_num,
			'reg': reg,
			'irq': irq,
			'global_id': global_id,
		}

		print spi_template % {
			'qup_num': qup_num,
			'engine_num': engine_num,
			'reg': reg,
			'irq': irq,
			'global_id': global_id,
		}

		# For now only take debug uart on the anointed one
		if global_id != 9:
			continue

		print uart_template % {
			'qup_num': qup_num,
			'engine_num': engine_num,
			'reg': reg,
			'irq': irq,
			'global_id': global_id,
		}

for qup_num, qup in enumerate(qups):
	for engine_num, pins in enumerate(qup['pins']):
		reg = qup['reg_base'] + engine_num * 0x4000
		irq = qup['irq_base'] + engine_num
		global_id = qup['id_base'] + engine_num

		print i2c_pins_template % {
			'qup_num': qup_num,
			'engine_num': engine_num,
			'reg': reg,
			'irq': irq,
			'global_id': global_id,
			'pin0': pins[0],
			'pin1': pins[1],
			'pin2': pins[2],
			'pin3': pins[3],
		}

for qup_num, qup in enumerate(qups):
	for engine_num, pins in enumerate(qup['pins']):
		reg = qup['reg_base'] + engine_num * 0x4000
		irq = qup['irq_base'] + engine_num
		global_id = qup['id_base'] + engine_num

		print spi_pins_template % {
			'qup_num': qup_num,
			'engine_num': engine_num,
			'reg': reg,
			'irq': irq,
			'global_id': global_id,
			'pin0': pins[0],
			'pin1': pins[1],
			'pin2': pins[2],
			'pin3': pins[3],
		}

for qup_num, qup in enumerate(qups):
	for engine_num, pins in enumerate(qup['pins']):
		reg = qup['reg_base'] + engine_num * 0x4000
		irq = qup['irq_base'] + engine_num
		global_id = qup['id_base'] + engine_num

		# For now only take debug uart on the anointed one
		if global_id != 9:
			continue

		print uart_pins_template % {
			'qup_num': qup_num,
			'engine_num': engine_num,
			'reg': reg,
			'irq': irq,
			'global_id': global_id,
			'pin0': pins[0],
			'pin1': pins[1],
			'pin2': pins[2],
			'pin3': pins[3],
		}

