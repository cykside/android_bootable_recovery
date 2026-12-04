/*
	Copyright 2012 bigbiff/Dees_Troy TeamWin
	This file is part of TWRP/TeamWin Recovery Project.

	TWRP is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	TWRP is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with TWRP.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "libtar/libtar.h"
#include "tarWrite.h"
#include "twcommon.h"

#define LIBTAR_DEFAULT_BUFFER_SIZE (1024U * 1024U) /* 1 MiB */
#define LIBTAR_PROGRESS_THRESHOLD  (1024ULL * 1024ULL) /* 1 MiB */

/*
 * All state is thread-local: encrypted backups/restores run several twrpTar
 * worker pthreads inside the same forked process.
 */
static __thread unsigned char *write_buffer = NULL;
static __thread unsigned buffer_size = LIBTAR_DEFAULT_BUFFER_SIZE;
static __thread unsigned buffer_loc = 0;
static __thread int eot_count = -1;
static __thread int prog_pipe = -1;
static __thread int last_write_fd = -1;
static __thread unsigned long long pending_no_buf_progress = 0;

static __thread unsigned char *read_buffer = NULL;
static __thread size_t read_buf_pos = 0;
static __thread size_t read_buf_len = 0;
static __thread int read_fd = -1;

static void report_progress(unsigned long long bytes) {
	if (prog_pipe <= 0 || bytes == 0)
		return;
	int saved_errno = errno;
	unsigned long long fs = bytes;
	ssize_t ret;
	do {
		ret = write(prog_pipe, &fs, sizeof(fs));
	} while (ret < 0 && errno == EINTR);
	errno = saved_errno;
}

static int write_all(int fd, const void *buf, size_t len) {
	const unsigned char *p = (const unsigned char *)buf;
	size_t written = 0;
	while (written < len) {
		ssize_t ret = write(fd, p + written, len - written);
		if (ret < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		if (ret == 0) {
			errno = EIO;
			return -1;
		}
		written += (size_t)ret;
	}
	return 0;
}

static void flush_pending_no_buf_progress(void) {
	if (pending_no_buf_progress > 0) {
		report_progress(pending_no_buf_progress);
		pending_no_buf_progress = 0;
	}
}

static int ensure_write_buffer(void) {
	if (write_buffer == NULL) {
		if (buffer_size < T_BLOCKSIZE)
			buffer_size = LIBTAR_DEFAULT_BUFFER_SIZE;
		write_buffer = (unsigned char *)malloc(buffer_size);
		if (write_buffer == NULL)
			return -1;
	}
	return 0;
}

static int flush_buffer_to_fd(int fd) {
	if (buffer_loc == 0)
		return 0;
	if (fd < 0)
		return -1;
	unsigned chunk = buffer_loc;
	if (write_all(fd, write_buffer, chunk) != 0) {
		LOGERR("Error writing tar file!\n");
		buffer_loc = 0;
		return -1;
	}
	buffer_loc = 0;
	report_progress((unsigned long long)chunk);
	return 0;
}

void reinit_libtar_buffer(void) {
	eot_count = -1;
	buffer_loc = 0;
	pending_no_buf_progress = 0;
}

void init_libtar_buffer(unsigned new_buff_size, int pipe_fd) {
	flush_pending_no_buf_progress();
	if (new_buff_size != 0) {
		if (new_buff_size < T_BLOCKSIZE)
			new_buff_size = T_BLOCKSIZE;
		if (new_buff_size != buffer_size) {
			free(write_buffer);
			write_buffer = NULL;
			buffer_size = new_buff_size;
		}
	} else if (write_buffer == NULL) {
		buffer_size = LIBTAR_DEFAULT_BUFFER_SIZE;
	}
	reinit_libtar_buffer();
	prog_pipe = pipe_fd;
}

void free_libtar_buffer(void) {
	if (buffer_loc > 0 && last_write_fd >= 0)
		flush_buffer_to_fd(last_write_fd);
	flush_pending_no_buf_progress();
	free(write_buffer);
	write_buffer = NULL;
	buffer_loc = 0;
	eot_count = -1;
	prog_pipe = -1;
	last_write_fd = -1;
}

ssize_t write_libtar_buffer(int fd, const void *buffer, size_t size) {
	if (size == 0)
		return 0;
	last_write_fd = fd;
	flush_pending_no_buf_progress();
	if (ensure_write_buffer() != 0)
		return -1;

	if (size >= buffer_size) {
		if (flush_buffer_to_fd(fd) != 0)
			return -1;
		if (write_all(fd, buffer, size) != 0)
			return -1;
		report_progress((unsigned long long)size);
		return (ssize_t)size;
	}

	if (buffer_loc + size > buffer_size) {
		if (flush_buffer_to_fd(fd) != 0)
			return -1;
	}

	memcpy(write_buffer + buffer_loc, buffer, size);
	buffer_loc += (unsigned)size;
	if (eot_count >= 0 && eot_count < 2)
		eot_count++;
	/* At the end of the tar file, libtar adds 2 blank blocks. Once both
	   EOT blocks have been buffered, flush everything immediately. */
	if (eot_count >= 2 || buffer_loc == buffer_size) {
		if (eot_count >= 2)
			eot_count = -1;
		if (flush_buffer_to_fd(fd) != 0)
			return -1;
	}
	return (ssize_t)size;
}

void flush_libtar_buffer(int fd) {
	last_write_fd = fd;
	if (pending_no_buf_progress > 0) {
		flush_pending_no_buf_progress();
		return;
	}
	if (buffer_loc > 0 && flush_buffer_to_fd(fd) != 0)
		LOGERR("Error flushing tar buffer!\n");
	eot_count = 0;
}

void init_libtar_no_buffer(int pipe_fd) {
	if (buffer_loc > 0 && last_write_fd >= 0)
		flush_buffer_to_fd(last_write_fd);
	free(write_buffer);
	write_buffer = NULL;
	buffer_loc = 0;
	eot_count = -1;
	pending_no_buf_progress = 0;
	prog_pipe = pipe_fd;
}

ssize_t write_libtar_no_buffer(int fd, const void *buffer, size_t size) {
	if (size == 0)
		return 0;
	last_write_fd = fd;
	if (write_all(fd, buffer, size) != 0)
		return -1;
	pending_no_buf_progress += (unsigned long long)size;
	if (pending_no_buf_progress >= LIBTAR_PROGRESS_THRESHOLD)
		flush_pending_no_buf_progress();
	return (ssize_t)size;
}

void init_libtar_read_buffer(void) {
	read_buf_pos = 0;
	read_buf_len = 0;
	read_fd = -1;
}

void free_libtar_read_buffer(void) {
	free(read_buffer);
	read_buffer = NULL;
	read_buf_pos = 0;
	read_buf_len = 0;
	read_fd = -1;
}

/*
 * Buffered readfunc for libtar: refills a 1 MiB buffer from the pipe/file and
 * always returns a full T_BLOCKSIZE block (except 0 at clean block-aligned EOF,
 * or -1 on I/O error / truncated archive), matching libtar's read() contract.
 */
ssize_t read_libtar_buffer(int fd, void *buffer, size_t size) {
	if (size == 0)
		return 0;
	if (read_buffer == NULL) {
		read_buffer = (unsigned char *)malloc(LIBTAR_DEFAULT_BUFFER_SIZE);
		if (read_buffer == NULL)
			return -1;
		read_buf_pos = 0;
		read_buf_len = 0;
		read_fd = -1;
	}
	if (fd != read_fd) {
		read_fd = fd;
		read_buf_pos = 0;
		read_buf_len = 0;
	}

	size_t copied = 0;
	while (copied < size) {
		if (read_buf_pos < read_buf_len) {
			size_t avail = read_buf_len - read_buf_pos;
			size_t n = (size - copied < avail) ? (size - copied) : avail;
			memcpy((unsigned char *)buffer + copied, read_buffer + read_buf_pos, n);
			read_buf_pos += n;
			copied += n;
			continue;
		}
		ssize_t r;
		do {
			r = read(fd, read_buffer, LIBTAR_DEFAULT_BUFFER_SIZE);
		} while (r < 0 && errno == EINTR);
		if (r < 0)
			return -1;
		if (r == 0) {
			if (copied == 0)
				return 0;
			errno = EINVAL; /* truncated block inside archive */
			return -1;
		}
		read_buf_pos = 0;
		read_buf_len = (size_t)r;
	}
	return (ssize_t)size;
}
