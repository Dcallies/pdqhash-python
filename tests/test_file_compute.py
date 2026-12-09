import os

import cv2
import numpy as np
import pytest

from pdqhash import compute_dihedral_file, compute_file
from pdqhash._fileio import read_image_file


@pytest.fixture
def file_io(tmp_path):
    """
    Exercise the disabled API as well as allowing a codec-enabled test run.
    """
    if os.environ.get("PDQHASH_TEST_FILE_IO") == "1":
        return
    try:
        compute_file(tmp_path / "missing")
    except NotImplementedError:
        pytest.skip("requires a codec-enabled build")
    except FileNotFoundError:
        pass


def test_file_reader_bound(tmp_path):
    path = tmp_path / "data"
    path.write_bytes(b"1234")
    assert read_image_file(path, 4) == b"1234"
    with pytest.raises(ValueError, match="too large"):
        read_image_file(path, 3)


@pytest.mark.skipif(not hasattr(os, "mkfifo"), reason="POSIX FIFO")
def test_file_reader_rejects_fifo(tmp_path):
    path = tmp_path / "fifo"
    os.mkfifo(path)
    with pytest.raises(ValueError, match="regular image file"):
        read_image_file(path, 4)


def test_both_file_apis_require_codec_build_or_report_missing_file(tmp_path):
    errors = []
    for compute in (compute_file, compute_dihedral_file):
        with pytest.raises((NotImplementedError, FileNotFoundError)) as caught:
            compute(tmp_path / "missing")
        errors.append(type(caught.value))
    assert errors[0] is errors[1]
    if os.environ.get("PDQHASH_TEST_FILE_IO") == "1":
        assert errors[0] is FileNotFoundError


@pytest.mark.usefixtures("file_io")
@pytest.mark.parametrize("extension", [".jpg", ".png"])
@pytest.mark.parametrize("shape", [(65, 71), (71, 523, 3), (523, 71, 3)])
def test_file_hashes_of_generated_images(tmp_path, extension, shape):
    pixels = np.random.default_rng(42).integers(0, 256, shape, dtype=np.uint8)
    # Deliberately unrelated suffix: selection is based on encoded contents.
    path = tmp_path / "image-é.data"
    encoded, contents = cv2.imencode(extension, pixels)
    assert encoded
    path.write_bytes(contents.tobytes())

    ordinary, quality = compute_file(path)
    dihedral, dihedral_quality = compute_dihedral_file(os.fsencode(path))
    assert ordinary.shape == (256,)
    assert ordinary.dtype == np.int_
    assert np.isin(ordinary, [0, 1]).all()
    assert len(dihedral) == 8
    assert all(vector.shape == (256,) for vector in dihedral)
    assert np.array_equal(dihedral[0], ordinary)
    assert dihedral_quality == quality
    assert 0 <= quality <= 100


@pytest.mark.usefixtures("file_io")
@pytest.mark.parametrize("compute", [compute_file, compute_dihedral_file])
def test_rejects_oversized_or_unsupported_images(tmp_path, compute):
    cases = [
        (".png", np.zeros((5, 8193), dtype=np.uint8)),
        (".png", np.zeros((5, 7, 4), dtype=np.uint8)),
        (".bmp", np.zeros((5, 7, 3), dtype=np.uint8)),
    ]
    for extension, pixels in cases:
        path = tmp_path / f"image{extension}"
        encoded, contents = cv2.imencode(extension, pixels)
        assert encoded
        path.write_bytes(contents.tobytes())
        with pytest.raises(ValueError):
            compute(path)
