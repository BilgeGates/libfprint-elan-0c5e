/*
 * ELAN 04f3:0c5e (firmware 0x3014) match-on-chip driver for libfprint
 * Copyright (C) 2026 Khatai Huseynzada
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

#pragma once

#include "fpi-device.h"

#define ELAN_LEGACY_RESET_DELAY_MS 2000
#define ELAN_LEGACY_CMD_TIMEOUT_MS 5000
#define ELAN_LEGACY_DRAIN_TIMEOUT_MS 20
#define ELAN_LEGACY_DRAIN_MAX 16
#define ELAN_LEGACY_READY_RETRIES 500
#define ELAN_LEGACY_EMPTY_READS_MAX 3

G_DECLARE_FINAL_TYPE (FpiDeviceElanmocLegacy, fpi_device_elanmoc_legacy, FPI,
                      DEVICE_ELANMOC_LEGACY, FpDevice)
