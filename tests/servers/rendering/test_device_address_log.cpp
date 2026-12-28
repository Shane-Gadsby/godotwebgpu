/**************************************************************************/
/*  test_device_address_log.cpp                                           */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_device_address_log)

#include "servers/rendering/device_address_log.h"

namespace TestDeviceAddressLog {

TEST_CASE("[DeviceAddressLog] A faulting address names the buffer that owns it, owned it, or ends below it") {
	DeviceAddressLog log;
	log.add(1, 0x1000, 0x100, 0x20000);
	log.set_name(1, "RT positions");
	log.add(2, 0x2000, 0x100, 0);
	log.set_name(2, "RT indices");

	CHECK(log.describe(0x1010).contains("\"RT positions\""));
	CHECK(log.describe(0x1010).contains("live, at offset 16"));
	CHECK(log.describe(0x10ff).contains("RT positions"));

	// One past the end belongs to no buffer: the nearest below is named with how far past it the address is.
	const String past = log.describe(0x1100);
	CHECK(past.contains("in no buffer; below it: buffer #1 \"RT positions\""));
	CHECK(past.contains("0 bytes past its end"));

	log.remove(1);
	CHECK(log.describe(0x1010).contains("\"RT positions\""));
	CHECK(log.describe(0x1010).contains("freed (free #"));

	// A new buffer at the same address: both are named.
	log.add(3, 0x1000, 0x40, 0);
	log.set_name(3, "RT hit table");
	CHECK(log.describe(0x1010).contains("RT hit table"));
	CHECK(log.describe(0x1010).contains("RT positions"));
	CHECK(log.describe(0x10).contains("none below it"));
}

} // namespace TestDeviceAddressLog
