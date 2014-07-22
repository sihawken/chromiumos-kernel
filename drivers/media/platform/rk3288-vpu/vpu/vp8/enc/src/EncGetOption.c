/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2013 ROCKCHIP PRODUCTS OY                 --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
------------------------------------------------------------------------------
--
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/string.h>
#include "../include/EncGetOption.h"
#include "../include/basetype.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. Local function prototypes
-----------------------------------------------------------------------------*/
static s32 _long_option(s32 argc, char **argv, struct option_s *option,
	struct argument_s *argument, char **opt_arg);
static s32 _short_option(s32 argc, char **argv, struct option_s *option,
	struct argument_s *argument, char **opt_arg);
static s32 _argument(s32 argc, char **argv, struct option_s *option,
	struct argument_s *argument, char **opt_arg, u32 lenght);
static s32 _get_next(s32 argc, char **argv, struct argument_s *argument,
		     char **opt_arg);

/*----------------------------------------------------------------------------
-
-	_enc_get_option
-
-	parse command line options. _this function should be called with argc
-	and argv values that are parameters of main(). _the function will parse
-	the next parameter from the command line. _the function returns the
-	next option character and stores the current plase to structure
-	argument_s. structure option_s contain valid options and matched option
-	and argument are argument_s structure.
-	for example:
-
-	option_s option[] = {
-		{"help",           'H', 0},	// _no armument
-		{"input",          'i', 1},	// _argument is compulsory
-		{"output",         'o', 2},	// _argument is optional
-		{NULL,              0,  0}	// _format of last line
-
-	_comman line format can be
-	--input filename
-	--input=filename
-	--inputfilename
-	-i filename
-	-i=filename
-	-ifilename
-
-	input	argc	argument count as passed to main().
-		argv	argument values as passed to main().
-		option	valid options and argument requirements.
-		argument option and argument return structure.
-
-	return	1	unknow option.
-		0	option and argument are OK.
-		-1	no more options.
-		-2	option match but argument is missing.
-
-----------------------------------------------------------------------------*/
s32 _enc_get_option(s32 argc, char **argv, struct option_s *option,
		    struct argument_s *argument)
{
	char *opt_arg = NULL;
	s32 ret;

	argument->opt_arg = "?";
	argument->short_opt = '?';
	argument->enable_arg = 0;

	if (_get_next(argc, argv, argument, &opt_arg) != 0)
		return -1;	/* end of options */

	/* long option */
	ret = _long_option(argc, argv, option, argument, &opt_arg);
	if (ret != 1)
		return ret;

	/* short option */
	ret = _short_option(argc, argv, option, argument, &opt_arg);
	if (ret != 1)
		return ret;

	/* _this is unknow option but option anyway so opt_arg must return */
	argument->opt_arg = opt_arg;

	return 1;
}

s32 _long_option(s32 argc, char **argv, struct option_s *option,
		 struct argument_s *argument, char **opt_arg)
{
	s32 i = 0;
	u32 lenght;

	if (strncmp("--", *opt_arg, 2) != 0)
		return 1;

	while (option[i].long_opt != NULL) {
		lenght = strlen(option[i].long_opt);
		if (strncmp(option[i].long_opt, *opt_arg + 2, lenght) == 0)
			goto match;
		i++;
	}
	return 1;

match:
	lenght += 2;		/* _because option start -- */
	if (_argument(argc, argv, &option[i], argument, opt_arg, lenght) != 0)
		return -2;

	return 0;
}

/*----------------------------------------------------------------------------

	_short_option

-----------------------------------------------------------------------------*/
s32 _short_option(s32 argc, char **argv, struct option_s *option,
		  struct argument_s *argument, char **opt_arg)
{
	s32 i = 0;
	char short_opt;

	if (strncmp("-", *opt_arg, 1) != 0)
		return 1;

	strncpy(&short_opt, *opt_arg + 1, 1);
	while (option[i].long_opt != NULL) {
		if (option[i].short_opt == short_opt)
			goto match;
		i++;
	}
	return 1;

match:
	if (_argument(argc, argv, &option[i], argument, opt_arg, 2) != 0)
		return -2;

	return 0;
}

/*----------------------------------------------------------------------------

	_argument

-----------------------------------------------------------------------------*/
s32 _argument(s32 argc, char **argv, struct option_s *option,
	struct argument_s *argument, char **opt_arg, u32 lenght)
{
	char *arg;

	argument->short_opt = option->short_opt;
	argument->long_opt = option->long_opt;
	arg = *opt_arg + lenght;

	/* _argument and option are together */
	if (strlen(arg) != 0) {
		/* _there should be no argument */
		if (option->enable_arg == 0)
			return -1;

		/* _remove = */
		if (strncmp("=", arg, 1) == 0)
			arg++;
		argument->enable_arg = 1;
		argument->opt_arg = arg;
		return 0;
	}

	/* _argument and option are separately */
	if (_get_next(argc, argv, argument, opt_arg) != 0) {
		/* _there is no more parameters */
		if (option->enable_arg == 1)
			return -1;
		return 0;
	}

	/* _parameter is missing if next start with "-" but
	   next time this option is OK so we must fix argument->opt_cnt */
	if (strncmp("-", *opt_arg, 1) == 0) {
		argument->opt_cnt--;
		if (option->enable_arg == 1)
			return -1;
		return 0;
	}

	/* _there should be no argument */
	if (option->enable_arg == 0)
		return -1;

	argument->enable_arg = 1;
	argument->opt_arg = *opt_arg;

	return 0;
}

s32 _get_next(s32 argc, char **argv, struct argument_s *argument,
	char **opt_arg)
{
	/* _end of options */
	if ((argument->opt_cnt >= argc) || (argument->opt_cnt < 0))
		return -1;
	*opt_arg = argv[argument->opt_cnt];
	argument->opt_cnt++;

	return 0;
}
