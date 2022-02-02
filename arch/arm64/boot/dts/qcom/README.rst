Qualcomm device tree style guidelines
=====================================

This document attempts to act as a "coding standards" guide for writing
device trees that live in the ``arch/arm64/boot/dts/qcom`` in the Linux
kernel.

This document does not replace the official `Devicetree Specification`_.
Instead it augments it in a few ways, namely:

1. The official specification focuses much more on describing **devices**
and this document focues more on describing **boards**.

2. It focues on Qualcomm-specific things. A large chunk is devoted to
describing pin config. Pin config is done is a bit differently per
SoC so it's out of the scope of the more generic document.

3. It talks about organization and structure of the device tree files. This
includes structure of the individual files as well as how it's expcted
that we split device tree source across different files.


The organization of device tree files
-------------------------------------

A simple example
~~~~~~~~~~~~~~~~

At its simplest, you'd expect to find all of the device tree source
for a given board based on an SoC (System on a Chip) in just two files:

* ``socname.dtsi`` - The device tree source describing the SoC. This
  describes CPUs, memory, and peripherals that are on the SoC itself. Many
  of the peripherals will be marked as ``status = "disabled"``. Not all boards
  will use all peripherals and boards are expected to mark ``status = "okay"``
  for perhiperals that they use. This file will also contain pin control
  definitions for "special function" of pins on the SoC.

* ``socname-board.dts`` - This will ``#include`` the ``socname.dtsi`` file and
  then make things concrete for a board. It will enable peripherals, define
  board-specific GPIOs, define pulls and drive strengths for pins, and add
  definitions for peripherals (regulators, for example) that are external
  to the SoC.

Adding in some PMICs
~~~~~~~~~~~~~~~~~~~~

If you take a look at Qualcomm device tree files, you'll often see some
extra files included with ``#include`` in a board's dts file. These are
includes for Qualcomm's PMICs. As an example:

::

  #include "pm6150.dtsi"
  #include "pm6150l.dtsi"

These files are much like the SoC dtsi file. They describe peripherals
that are part of a given PMIC and if a board is using the given PMIC
then it will include the dtsi file. In general peripherals will be marked
with ``status = "disabled"`` and then individual boards will enable
peripherals that they are using.

It should be noted, though, that these PMIC dtsi files generally don't
detail the actual regulators. Regulator voltages tend to be board or
design specific and so specifying them in the generic dtsi file doesn't
buy very much.

The interface between devicetree source files
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

When looking at some sample PMIC dtsi files, you might notice something
a bit strange. Qualcomm PMIC dtsi files tend to have a section of them
that looks something like this:

::

  &spmi_bus {
    ...
  };

What that means is that you should take whatever node was previously
tagged with the ``spmi_bus`` label and add some more stuff to it.

There are two things worth mentioning here:

1. Though you can insert a ``phandle`` reference to a node defined later
in the device tree, you can't add properties / sub nodes to a node
defined later in the device tree. This can force #include files to need
to be done in very specific orders.

2. It can be really hard to organize device tree files without things
getting really confusing really fast. It's roughly akin to writing a
large program and being forced to use only global variables--no locals
and no function parameters. It's possible to do, but you need to be
very careful.

Stated succinctly: the interface between device tree files is mostly
a set of labels that are required and a set of labels that are defined.

Don't break the SoC file up into multiple files
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Someone just starting with device tree files might look at some of the
Qualcomm SoC device tree files and cringe at how long they are. A
perfectly reasonable instinct here is to think that we should be breaking
these files up into smaller chunks. However, thus far folks have decided
that breaking SoC dtsi files into chunks isn't useful and it's better to
just focus on keeping the SoC dtsi files sorted in a sane way.

How to deal with "cousin" boards
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Anyone who has done hardware development will tell you that boards are
rarely designed "from scratch". Usually a board is designed by starting
with a similar board and then making changes. One can think of boards
related in this way as "cousins".

Obviously cousin boards are very similar to one another and it can seem
wasteful to copy/paste all the same stuff from one board over to the
next. Is there any solution that's better?

About the best you can do here is to factor out the device tree bits that
happen to be common between the cousin boards into a separate ``dtsi``
file that's included by all the cousin boards. You could call the file
hodling the common bits the "baseboard" ``dtsi`` file. The set of things
that go in the "baseboard" file is actually fairly arbitrary and doesn't
necessarily have any rhyme or reason to it. It's simply the things that
the people making the similar boards happened not to change. As more cousin
boards show up, naturally things will "bubble" down out of the baseboard
file and into individual boards.

**NOTE**: at times, it can be cleaner to simply copy/paste device tree
sources instead of trying to use a common "baseboard" file. While this
can seem like needless repetition, it can often lead to more readable and
understandable device tree sources. The "baseboard" concept is probably
most appropriate if a single person or group is involved in the development
of all of the cousin boards.

Multiple revisions of the same board
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

As a bit of a special case of "cousin" boards is when we want to support
multiple revisions of the same board. This is quite common on Chromebooks
where the bootloader can read a "revision ID" and will then pick a device
tree based on the revision information. Usually later revisions of the
same board are nearily identical to previous revisions with a small tweak
here or there.

The general rule of thumb for supporting multiple revisions is that
ugliness should be pushed to "older" revisions, especially if those older
revisions were never shipped to customers. Thus the "latest" revision
should have the cleanest device tree file and older revisions might
override things.

When supporting multiple revisions we generally put the latest revision
device tree source in a board ``dtsi`` file and then have multiple ``dts``
files that include it.

Boards and SKUs and Revisions, Oh My!
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

On Chromebooks, the bootloader not only had the ability to pick a device
tree based on a board "revision ID", it can also pick a device tree based
on a "SKU ID". This is used when we have several nearly identical boards
but they have different components in them that can't be probed.

Usually common bits are put in a ``dtsi`` file, but if the difference
is very small then, at times, it's OK to simply have one ``dts`` file
include the other and override the things that are different.

It's art, not science
~~~~~~~~~~~~~~~~~~~~~

In general with device tree organization, there's not always hard and
fast rules for how to keep it organized. There are judgement calls to make
between simply duplicating device tree code vs. trying to share at the
cost of a spaghetti-like structure. The best advice is to simply use
good judgement.


Pinctrl
-------

Defining how the SoCs pins are handled is a big chunk of device tree source.
Here are some general rules.

Only special-purpose pins in SoC dtsi files
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

As a general rule, there should be no use of ``function = "gpio"`` in
the SoC ``dtsi`` file. Even if the reference board for a given SoC
happened to hook up a pin to a given GPIO that doesn't mean that all
boards will do so. The definition of that pin belongs in a board-specific
device tree file.

As with any rule, there are exceptions. If there is a pin that's well
defined for a given SoC but might sometimes be configured in "GPIO" mode
then it's fine to put it in the SoC ``dtsi`` file. As an example, the
SPI chip select is well defined but is sometimes run in GPIO mode for
efficiency.

No pulls or drive strength in SoC dtsi files
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

In general pull definitions and pin drive strengths belong in board
files and not SoC ``dtsi`` files. Some boards may have external pulls
and some may rely on the internal ones. Some borads may need stronger
drive strengths and others may be OK with something lower.

"pinconf" and "pinmux" subnodes
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

In some older device tree files, it was common to see a pattern that
looked like this:

::

	ts_reset_l: ts-reset-l {
		pinmux  {
			pins = "gpio8";
			function = "gpio";
		};

		pinconf {
			pins = "gpio8";
			bias-disable;
			drive-strength = <2>;
		};
	};

This is now discouraged. For new dtsi files the above should be:

::

	ts_reset_l: ts-reset-l {
		pins = "gpio8";
		function = "gpio";
		bias-disable;
		drive-strength = <2>;
	};

Pin naming in board dts files
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

In board files pins should generally be named to match schematics as
exactly as possible but with the caveat that node names should have
dashes instead of underscores and names should be made lower case,
since the user of underscores in node names is discouraged in device
tree files. All pinctrl nodes should have a label as well, though
underscores should be used there.

For instance, if a schematic calls a pin ``EN_PP3300_DX_EDP`` then
you'd define a node like this:

::

	en_pp3300_dx_edp: en-pp3300-dx-edp {
		pins = "gpio80";
		function = "gpio";
		bias-disable;
		drive-strength = <2>;
	};

Pinctrl property ordering
~~~~~~~~~~~~~~~~~~~~~~~~~

In general pinctrl properties should be sorted like this:
1. ``pins`` - This is first because it's simply the most important property.
2. ``function`` - The second most important property.
3. All other properties, sorted alphabetically.

When to specify which pinctrl properties
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

There are a lot of pinctrl properties that can be specified on pins
for Qualcomm's SoCs. That doesn't mean you should set them all. Here's
a handy guide!

* For output pins you should nearly always set ``bias-disable`` when you
  know that the pins are actively being driven. Failing to do this will
  simply burn extra power.
* For output pins you should nearly always set a ``drive-strength``.
  There is no default, so if you don't specify a ``drive-strength`` then
  you're relying on the bootloader to set these for you.
* For pins that are always inputs you shouldn't set ``drive-strength``.
  This property simply doesn't do anything for input pins.
* There are very few reasons to ever specify ``input-enable`` when
  dealing with pins on the Qualcomm SoC. Qualcomm pins can always be
  read. In fact, the current ``input-enable`` property for Qualcomm pinctrl
  appears to actually mean ``output-disable``. The only time you might want
  to use this would be to _disable_ the output of a pin using the pinctrl
  framework instead of the GPIO framework.
* It can make sense to specify ``output-high`` or ``output-low`` for
  Qualcomm pins. This can direct a pin to one of these states using the
  pinctrl framework.
* It is encouraged to always specify the ``function`` of all pins, though
  in the case of GPIO pins it's not truly required. At least in Linux when
  software uses a Qualcomm pin as a GPIO its function gets automatically
  set.

The pinctrl framework vs. the GPIO framework
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

In Linux there are two separate but related frameworks: the pinctrl framework
and the GPIO framework. Although the device tree is supposed to be written
in a way that is OS-agnostic, inevitably some of the behaviors of the OS
end up affecting how the device tree is written.

In this case, there are a few things that can be done _either_ by the
pinctrl framework or the GPIO framework. Notably, these are:

* Disable / enable a pin's output (AKA decide whether the pin is being
  actively driven). In the device tree, a pin is specified to have its output
  disabled by (confusingly) setting the ``input-enable`` property. A pin
  is specified to have its output enabled by setting the ``output-high`` or
  ``output-low`` property. In the GPIO framework the same thing can be
  accomplished by setting a pin's "direction".
* If a pin is an output, whether we're driving it high or low. This is
  the ``output-high`` / ``output_low`` properties. In the GPIO framework
  the same thing can be accomplished by setting a pin's "level".
* Whether a pin is configured as a "GPIO" or as a special function.
  This is the ``function`` property. In the GPIO framework, "request"ing
  a pin will automatically mux it to be a GPIO, though there is no way
  to go the other way.

In general neither the pinctrl framework nor the GPIO framework prevents
changes from the other, so whichever thing happened last controls the
state of the pin. That means, generally, that setting these types of things
using the pinctrl framework is used when a pin needs to be in a certain state
as a result of a standard pinctrl transition. This can be useful in
specifying the default states that a pin should be in at bootup, at driver
probe time, or at low power time.

Low power states for pins
~~~~~~~~~~~~~~~~~~~~~~~~~

At times, it makes sense to adjust pinctrl state when a device is put into
a low power mode. This is done by specifying a "sleep" pinctrl configuration.
It's up to the driver controlling a device when the transition to the "sleep"
configuration happens.

Setting a "sleep" pinctrl configuration shouldn't be done "just because"
but should be done in a thoughtful manner. Notably:

* It might be marginally less power if a pin is being driven to switch the
  drive strength down to 2 in the sleep config.
* Unless it's known that everything that a pin is connected to us fully
  powered off during sleep, it's good to configure a pull on a pin to keep it
  from floating between various states. This is because pin state transitions
  can cause power draw even if no software is actively reading the pin.
  Using ``bias-bus-hold`` can be a simple/safe way to accomplish this since
  it will act as a "keeper" and keep the line from transitioning.


Organization within SoC dtsi files
----------------------------------

An SoC dtsi file should be organized like this:

1. ``#include`` of bindings files that define symbols used by this dtsi file
or that are relevant for peripherals provided by this SoC.

2. The device tree root, AKA ``/ {``

3. Top

::

  #include <...>


Organization within board dts files
------------------------------------

Avoid replicating hierarchies
-----------------------------

Indentation
-----------

Naming of nodes
---------------

Ordering of nodes
-----------------

Ordering of properties within nodes
-----------------------------------


.. _Devicetree Specification: https://www.devicetree.org/specifications/