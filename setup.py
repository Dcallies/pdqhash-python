# -*- coding: utf-8 -*-

import os
import pathlib
import sys
from setuptools import setup
from setuptools.command.build_ext import build_ext
from setuptools.extension import Extension
import numpy


COMPILE_ARGS = ["/std:c++14"] if sys.platform == "win32" else ["-std=c++11"]


def codec_options():
    """
    An explicit opt-in keeps existing builds independent of JPEG/PNG libraries.
    Paths and library names are supplied by the builder's native toolchain.
    """
    enabled = os.environ.get("PDQHASH_ENABLE_FILE_IO", "0")
    if enabled == "0":
        return {}
    if enabled != "1":
        raise ValueError("PDQHASH_ENABLE_FILE_IO must be 0 or 1")

    def paths(name):
        return [path for path in os.environ.get(name, "").split(os.pathsep) if path]

    default_libraries = "jpeg,libpng16,zlib" if sys.platform == "win32" else "jpeg,png,z"
    libraries = os.environ.get("PDQHASH_CODEC_LIBRARIES", default_libraries)
    return {
        "define_macros": [("PDQHASH_ENABLE_FILE_IO", "1")],
        "include_dirs": paths("PDQHASH_CODEC_INCLUDE_DIRS"),
        "library_dirs": paths("PDQHASH_CODEC_LIBRARY_DIRS"),
        "libraries": [library.strip() for library in libraries.split(",")],
    }


# Extension options apply to compilation and linking, including wheel builds.
CODECS = codec_options()
EXTENSIONS = [
    Extension(
        "pdqhash.bindings",
        ["pdqhash/bindings.pyx", "src/file_hashing.cpp"],
        include_dirs=["ThreatExchange", "include", numpy.get_include()]
        + CODECS.pop("include_dirs", []),
        depends=["include/file_hashing.h"],
        language="c++",
        extra_compile_args=COMPILE_ARGS,
        **CODECS,
    )
]

class BuildExt(build_ext):
    def finalize_options(self):
        super().finalize_options()
        # Codec options come from the environment, not source timestamps. Do
        # not reuse objects or a shared library compiled with different flags.
        self.force = True


exec(pathlib.Path("pdqhash/_version.py").read_text())
setup(
    ext_modules=EXTENSIONS,
    cmdclass={"build_ext": BuildExt},
    version=__version__,  # type: ignore
)
