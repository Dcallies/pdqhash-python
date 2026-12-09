#include "patches.h"
#include "file_hashing.h"

// The MSVC random alias is needed by the existing array translation unit,
// not by this one, and should not affect the codec or CImg headers.
#ifdef _MSC_VER
#undef random
#endif

#include <stdexcept>

#ifdef PDQHASH_ENABLE_FILE_IO

#include <csetjmp>
#include <cstdio>
#include <cstring>
#include <vector>

#include <jpeglib.h>
#include <png.h>

#include <pdq/cpp/downscaling/downscaling.h>
#include <pdq/cpp/hashing/pdqhashing.h>

#define cimg_display 0
#define cimg_verbosity 0
#include <pdq/cpp/CImg.h>

namespace {

constexpr unsigned kMaxDimension = 8192;
constexpr unsigned kMaxPixels = 16 * 1024 * 1024;
// Match the pinned reference's square pre-resize, not the array API.
constexpr unsigned kDownsampleDimension = 512;

struct Pixels {
  unsigned width = 0;
  unsigned height = 0;
  unsigned channels = 0;
  std::vector<unsigned char> bytes;

  std::size_t stride() const { return width * channels; }
};

bool supported_size(unsigned width, unsigned height) {
  return width && height && width <= kMaxDimension &&
      height <= kMaxDimension && width <= kMaxPixels / height;
}

// Keep all codec state in the calling frame. The frames with setjmp hold
// only trivially destructible locals, so codec errors cannot skip RAII.
struct JpegError {
  jpeg_error_mgr base{};
  std::jmp_buf jump;
};

struct JpegDecoder {
  jpeg_decompress_struct info{};
  JpegError error{};
  jpeg_progress_mgr progress{};
  ~JpegDecoder() { jpeg_destroy_decompress(&info); }
};

void jpeg_error(j_common_ptr info) {
  auto* error = reinterpret_cast<JpegError*>(info->err);
  std::longjmp(error->jump, 1);
}

void jpeg_message(j_common_ptr info, int level) {
  if (level < 0) {
    // Do not return a hash for a partially decoded image.
    jpeg_error(info);
  }
}

void jpeg_progress(j_common_ptr info) {
  auto* decoder = reinterpret_cast<j_decompress_ptr>(info);
  if (decoder->input_scan_number > 64) {
    jpeg_error(info);
  }
}

bool read_jpeg(
    JpegDecoder& decoder,
    const unsigned char* data,
    std::size_t size,
    Pixels& pixels) {
  auto& info = decoder.info;
  info.err = jpeg_std_error(&decoder.error.base);
  info.err->error_exit = jpeg_error;
  info.err->emit_message = jpeg_message;
  if (setjmp(decoder.error.jump)) {
    return false;
  }
  jpeg_create_decompress(&info);
  decoder.progress.progress_monitor = jpeg_progress;
  info.progress = &decoder.progress;
  jpeg_mem_src(&info, data, static_cast<unsigned long>(size));
  if (jpeg_read_header(&info, TRUE) != JPEG_HEADER_OK ||
      !supported_size(info.image_width, info.image_height) ||
      info.data_precision != 8 ||
      (info.jpeg_color_space != JCS_GRAYSCALE &&
       info.jpeg_color_space != JCS_RGB && info.jpeg_color_space != JCS_YCbCr)) {
    return false;
  }
  // Use the same libjpeg defaults as the pinned CImg JPEG loader.
  if (!jpeg_start_decompress(&info) ||
      !supported_size(info.output_width, info.output_height) ||
      (info.output_components != 1 && info.output_components != 3)) {
    return false;
  }
  pixels.width = info.output_width;
  pixels.height = info.output_height;
  pixels.channels = info.output_components;
  pixels.bytes.resize(pixels.stride() * pixels.height);
  while (info.output_scanline < info.output_height) {
    JSAMPROW row = pixels.bytes.data() + info.output_scanline * pixels.stride();
    if (jpeg_read_scanlines(&info, &row, 1) != 1) {
      return false;
    }
  }
  return jpeg_finish_decompress(&info) == TRUE;
}

struct PngDecoder {
  const unsigned char* data;
  std::size_t remaining;
  png_structp png = nullptr;
  png_infop info = nullptr;
  std::vector<png_bytep> rows;

  PngDecoder(const unsigned char* data, std::size_t size)
      : data(data), remaining(size) {}
  ~PngDecoder() { png_destroy_read_struct(&png, &info, nullptr); }
};

void PNGCBAPI png_error_jump(png_structp png, png_const_charp) {
  png_longjmp(png, 1);
}

void PNGCBAPI png_ignore_warning(png_structp, png_const_charp) {}

void PNGCBAPI png_read_bytes(png_structp png, png_bytep out, png_size_t size) {
  auto* decoder = static_cast<PngDecoder*>(png_get_io_ptr(png));
  if (size > decoder->remaining) {
    png_error(png, "Read beyond end of PNG");
    return;
  }
  std::memcpy(out, decoder->data, size);
  decoder->data += size;
  decoder->remaining -= size;
}

bool read_png(PngDecoder& decoder, Pixels& pixels) {
  decoder.png = png_create_read_struct(
      PNG_LIBPNG_VER_STRING, nullptr, png_error_jump, png_ignore_warning);
  if (!decoder.png) {
    return false;
  }
  if (setjmp(png_jmpbuf(decoder.png))) {
    return false;
  }
  decoder.info = png_create_info_struct(decoder.png);
  if (!decoder.info) {
    return false;
  }
  png_structp png = decoder.png;
  png_infop info = decoder.info;
  png_set_read_fn(png, &decoder, png_read_bytes);
  png_set_user_limits(png, kMaxDimension, kMaxDimension);
  png_set_chunk_cache_max(png, 32);
  png_set_chunk_malloc_max(png, 1024 * 1024);
  png_read_info(png, info);
  unsigned width = png_get_image_width(png, info);
  unsigned height = png_get_image_height(png, info);
  int color = png_get_color_type(png, info);
  if (!supported_size(width, height) || png_get_bit_depth(png, info) != 8 ||
      (color != PNG_COLOR_TYPE_GRAY && color != PNG_COLOR_TYPE_RGB) ||
      png_get_valid(png, info, PNG_INFO_tRNS)) {
    return false;
  }
  // For these formats CImg preserves the original 8-bit samples. Do not
  // apply gamma correction, profiles, or implicit channel conversion.
  pixels.width = width;
  pixels.height = height;
  pixels.channels = color == PNG_COLOR_TYPE_GRAY ? 1 : 3;
  png_set_interlace_handling(png);
  png_read_update_info(png, info);
  if (png_get_rowbytes(png, info) != pixels.stride()) {
    return false;
  }
  pixels.bytes.resize(pixels.stride() * height);
  decoder.rows.resize(height);
  for (unsigned y = 0; y < height; ++y) {
    decoder.rows[y] = pixels.bytes.data() + y * pixels.stride();
  }
  png_read_image(png, decoder.rows.data());
  png_read_end(png, nullptr);
  return true;
}

// CImg's in-memory resize is the only CImg operation used by this binding.
// Its generic loader can invoke external decoders, and the pinned file
// hasher exits the process on unsupported channel counts.
std::vector<float> make_luma(const Pixels& pixels, int& rows, int& cols) {
  using namespace facebook::pdq::downscaling;
  cimg_library::CImg<unsigned char> image(
      pixels.width, pixels.height, 1, pixels.channels);
  const std::size_t plane_size = pixels.width * pixels.height;
  for (unsigned c = 0; c < pixels.channels; ++c) {
    auto* plane = image.data(0, 0, 0, c);
    for (std::size_t i = 0; i < plane_size; ++i) {
      plane[i] = pixels.bytes[i * pixels.channels + c];
    }
  }
  if (pixels.width > kDownsampleDimension ||
      pixels.height > kDownsampleDimension) {
    image.resize(kDownsampleDimension, kDownsampleDimension);
  }
  rows = image.height();
  cols = image.width();
  std::vector<float> luma(rows * cols);
  if (pixels.channels == 1) {
    fillFloatLumaFromGrey(image.data(), rows, cols, cols, 1, luma.data());
  } else {
    fillFloatLumaFromRGB(
        image.data(0, 0, 0, 0),
        image.data(0, 0, 0, 1),
        image.data(0, 0, 0, 2),
        rows,
        cols,
        cols,
        1,
        luma.data());
  }
  return luma;
}

} // namespace
#endif

namespace pdqhash {

std::size_t max_image_file_bytes() {
  return 32 * 1024 * 1024;
}

bool file_io_enabled() {
#ifdef PDQHASH_ENABLE_FILE_IO
  return true;
#else
  return false;
#endif
}

void hash_encoded_image(
    const unsigned char* data,
    std::size_t size,
    facebook::pdq::hashing::Hash256* hashes,
    int& quality,
    bool dihedral) {
#ifdef PDQHASH_ENABLE_FILE_IO
  using namespace facebook::pdq::hashing;
  if (size > max_image_file_bytes()) {
    throw std::invalid_argument("Image file is too large");
  }
  Pixels pixels;
  if (size >= 8 && png_sig_cmp(data, 0, 8) == 0) {
    PngDecoder decoder(data, size);
    if (!read_png(decoder, pixels)) {
      throw std::invalid_argument("Unsupported or unreadable PNG image");
    }
  } else if (size >= 2 && data[0] == 0xff && data[1] == 0xd8) {
    JpegDecoder decoder;
    if (!read_jpeg(decoder, data, size, pixels)) {
      throw std::invalid_argument("Unsupported or unreadable JPEG image");
    }
  } else {
    throw std::invalid_argument("Expected a JPEG or PNG image");
  }

  int rows, cols;
  auto luma = make_luma(pixels, rows, cols);
  std::vector<float> scratch(luma.size());
  float buffer64x64[64][64];
  float buffer16x64[16][64];
  float buffer16x16[16][16];
  if (dihedral) {
    float aux[16][16];
    if (!pdqDihedralHash256esFromFloatLuma(
            luma.data(), scratch.data(), rows, cols, buffer64x64, buffer16x64,
            buffer16x16, aux, hashes, hashes + 1, hashes + 2, hashes + 3,
            hashes + 4, hashes + 5, hashes + 6, hashes + 7, quality)) {
      throw std::runtime_error("Could not compute dihedral PDQ hashes");
    }
  } else {
    pdqHash256FromFloatLuma(
        luma.data(), scratch.data(), rows, cols, buffer64x64, buffer16x64,
        buffer16x16, hashes[0], quality);
  }
#else
  (void)data;
  (void)size;
  (void)hashes;
  (void)quality;
  (void)dihedral;
  throw std::logic_error("PDQ file support is disabled");
#endif
}

} // namespace pdqhash
