import os
import stat


def read_image_file(path, max_bytes):
    """
    Read a bounded snapshot from one regular file descriptor.

    O_NONBLOCK prevents a FIFO from blocking the initial open on POSIX. Checking
    the descriptor, rather than the path, prevents swapping the file between
    the regular-file check and the read.
    """
    flags = os.O_RDONLY | getattr(os, "O_BINARY", 0) | getattr(os, "O_NONBLOCK", 0)
    fd = os.open(path, flags)
    try:
        info = os.fstat(fd)
        if not stat.S_ISREG(info.st_mode):
            raise ValueError("Expected a regular image file")
        if info.st_size > max_bytes:
            raise ValueError("Image file is too large")
        with os.fdopen(fd, "rb", closefd=False) as file:
            data = file.read(max_bytes + 1)
        if len(data) > max_bytes:
            raise ValueError("Image file is too large")
        return data
    finally:
        os.close(fd)
