/*
   pensieve_log.h
	- Logging helpers.

   Copyright 2021  Abhishek Bhardwaj <abhishekbh@chromium.org>

   This program is free software: you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.
   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.
   You should have received a copy of the GNU General Public License
   along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef PENSIEVE_LOG_H_
#define PENSIEVE_LOG_H_

#include <linux/kernel.h>

#include "pensieve_common.h"

static void log_info(const char* fmt, ...)
{
	va_list args;
	va_start(args, fmt);
	pr_info("%s: ", DRIVER_NAME);
	vprintk(fmt, args);
	va_end(args);
}

static void log_err(const char* fmt, ...)
{
	va_list args;
	va_start(args, fmt);
	pr_err("%s: ", DRIVER_NAME);
	vprintk(fmt, args);
	va_end(args);
}

#ifndef LOG_INFO
#define LOG_INFO(fmt, args...) \
		log_info(fmt, ## args)
#endif

#ifndef LOG_ERR
#define LOG_ERR(fmt, args...) \
		log_err(fmt, ## args)
#endif

#endif
