// SPDX-License-Identifier: GPL-2.0
// Copyright 2019 Google LLC.

#define CREATE_TRACE_POINTS
#include "cros_ec_trace.h"

/* We need to export the trace symbols because cros_ec_trace module is
 * compiled as its own module instead of being compiled into a larger module.
 * Ideally all the CROS EC object files would be combined into a single
 * module and then exporting would no longer be required.
 */
EXPORT_SYMBOL(__tracepoint_cros_ec_cmd);
