/*
   pensieve_chardev.h
	- Creates and implements the character device and ioctl API for
          user space to send memory to the host.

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

#ifndef PENSIEVE_CHARDEV_H
#define PENSIEVE_CHARDEV_H

#include "pensieve_common.h"

int create_char_devs(struct pensieve_driver_priv *driver_priv);
void destroy_char_devs(struct pensieve_driver_priv *driver_priv);

#endif
