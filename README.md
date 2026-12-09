# pdqhash-python

These are Python bindings to the PDQ perceptual hash released by Facebook. The bindings are provided under the MIT license. See `ThreatExchange/LICENSE` for the pinned PDQ sources and the license notice in `ThreatExchange/pdq/cpp/CImg.h` for CImg.

## Installation

```
pip install pdqhash
```

## Usage

```python
import pdqhash

image = cv2.imread(os.path.join('tests', 'images', image_name))
image = cv2.cvtColor(image, cv2.COLOR_BGR2RGB)
hash_vector, quality = pdqhash.compute(image)

# Get all the rotations and flips in one pass.
# hash_vectors is a list of vectors in the following order
# - Original
# - Rotated 90 degrees
# - Rotated 180 degrees
# - Rotated 270 degrees
# - Flipped vertically
# - Flipped horizontally
# - Rotated 90 degrees and flipped vertically
# - Rotated 90 degrees and flipped horizontally
hash_vectors, quality = pdqhash.compute_dihedral(image)

# Get the floating point values of the hash.
hash_vector_float, quality = pdqhash.compute_float(image)
```

## Opt-in JPEG/PNG file hashing

```python
from pathlib import Path
import pdqhash

hash_vector, quality = pdqhash.compute_file(Path("photo.jpg"))
hash_vectors, quality = pdqhash.compute_dihedral_file(Path("photo.jpg"))
```

These functions take a filesystem path and return the same vector/quality
shapes and dihedral order as the array functions. They use the pinned C++ file
pipeline's square pre-resize (to 512 × 512 when either dimension exceeds 512),
luma conversion, and PDQ hash. They decode in-process; the array functions and
their preprocessing are unchanged.

File hashing accepts 8-bit grayscale and RGB JPEG/PNG (including standard
YCbCr JPEG), not CMYK JPEG or PNG with transparency, a palette, or another bit
depth. Format is detected by contents. Limits are 32 MiB encoded, 8192 pixels
per axis, 16 Mi pixels decoded, and 64 JPEG scans. Unsupported or unreadable
image contents raise `ValueError`; filesystem errors propagate as `OSError`.
Only regular files are accepted.

For a test build, initialize the pinned ThreatExchange submodule and build with
`PDQHASH_ENABLE_FILE_IO=1` (for example, on Linux/macOS,
`PDQHASH_ENABLE_FILE_IO=1 python -m pip install .`). Use libjpeg-turbo 2.x or
later with the 8-bit API and `jpeg_mem_src` enabled, libpng 1.6, and zlib
development inputs. If the compiler
cannot find them, set `PDQHASH_CODEC_INCLUDE_DIRS` and
`PDQHASH_CODEC_LIBRARY_DIRS` to path-separated directories (`:` on Linux/macOS,
`;` on Windows). For MSVC set the same environment variables before invoking
pip. `PDQHASH_CODEC_LIBRARIES` overrides the comma-separated linker names
(defaults: `jpeg,png,z` or `jpeg,libpng16,zlib` on MSVC). For dynamic builds,
the matching shared libraries must also be available to the platform's loader.
The default build does not require these libraries; the file APIs raise
`NotImplementedError` in that build. Set `PDQHASH_TEST_FILE_IO=1` when running
`python -m pytest tests/test_file_compute.py` against a codec-enabled build so
a missing build flag fails the tests instead of skipping the codec cases.

## Contributing

- Set up local development using `make init` (you need to have `pipenv` installed)
- Run tests using `make test`
- Run tests in Docker using `make docker_test`

## Publishing New Versions
To publish a new version, do the following:

1. Bump the version number in `pdqhash/_version.py`
2. Create a new tag (e.g., `v0.2.8`) for the new version.
3. Push to GitHub.
4. Run the build workflow.
5. Download the artifacts and publish to PyPi.
