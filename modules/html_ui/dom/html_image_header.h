/**************************************************************************/
/*  html_image_header.h                                                   */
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

#pragma once

#include "core/math/vector2i.h"
#include "core/string/ustring.h"

// The size an image's own header declares, read without decoding it, so that a decompression bomb (a few hundred bytes that
// inflate to gigabytes) is refused before any pixel memory is allocated. ResourceGate::image_header_ok() applies the page's
// html_ui/limits/max_image_dimension to it. PNG, JPEG, WebP, BMP, DDS, Radiance HDR, OpenEXR, KTX (1 and 2) and (by its .tga extension) TGA are read; SVG's
// root size is read by svg_read_info(). A format not listed here (or a header that is cut off or does not say) reports "unknown",
// and the decoded image is still checked afterwards.

namespace HtmlUI {

// The pixel size of the image whose first bytes (or all of them) are p_data. False when the format is not recognised or the
// header does not reach the size. p_file_name only breaks the tie for formats with no signature (TGA by its extension).
bool html_ui_image_header_size(const uint8_t *p_data, int64_t p_length, Vector2i &r_size, const String &p_file_name = String());
// The same for a file, reading only the header (a JPEG's size can sit after large metadata segments, so it seeks over them).
bool html_ui_image_file_header_size(const String &p_path, Vector2i &r_size);

} // namespace HtmlUI
