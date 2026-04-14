#include <stddef.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <assert.h>
#include <string.h>
#include <liburing.h>

#define CHECK(cond, fmt, ...)                          \
    do {                                               \
        if (!(cond)) {                                 \
            fprintf(stderr, fmt "\n", ##__VA_ARGS__);  \
            io_uring_queue_exit(&ring);                \
			close(src_fd);                             \
			close(dst_fd);                             \
			return 1;                                  \
        }                                              \
    } while (0)

#define BLK_SIZE 4096

int main(int argc, char **argv) {
	if (argc != 3) {
		fprintf(stderr, "Usage: %s <source> <destination>\n", argv[0]);
		return 1;
	}

	int src_fd = open(argv[1], O_RDONLY);
	if (src_fd < 0) {
		perror("open source");
		return 1;
	}

	struct stat st;
	if (fstat(src_fd, &st) < 0) {
		perror("fstat");
		close(src_fd);
		return 1;
	}
    assert(st.st_size % BLK_SIZE == 0);

	int dst_fd = open(argv[2], O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (dst_fd < 0) {
		perror("open destination");
		close(src_fd);
		return 1;
	}

	// IO_URING setup
	struct io_uring ring;
	if (io_uring_queue_init(1, &ring, 0) < 0) {
		perror("io_uring_queue_init");
		close(src_fd);
		close(dst_fd);
		return 1;
	}

	char buffer[BLK_SIZE];
	struct io_uring_sqe *sqe;
	struct io_uring_cqe *cqe;
	int ret;

	for (off_t offset = 0; offset < st.st_size; offset += BLK_SIZE) {
		// Read
		sqe = io_uring_get_sqe(&ring);
		CHECK(sqe != NULL, "io_uring_get_sqe (read) failed");

		io_uring_prep_read(sqe, src_fd, buffer, BLK_SIZE, offset);

		ret = io_uring_submit(&ring);
		CHECK(ret == 1, "io_uring_submit (read) failed: %s", strerror(-ret));

		ret = io_uring_wait_cqe(&ring, &cqe);
		CHECK(ret >= 0, "io_uring_wait_cqe (read) failed: %s", strerror(-ret));
		CHECK(cqe->res == BLK_SIZE, "read CQE failed: expected %d got %d", BLK_SIZE, cqe->res);
		
		io_uring_cqe_seen(&ring, cqe);

		// Write
		sqe = io_uring_get_sqe(&ring);
        CHECK(sqe != NULL, "io_uring_get_sqe (write) failed");

		io_uring_prep_write(sqe, dst_fd, buffer, BLK_SIZE, offset);

		ret = io_uring_submit(&ring);
		CHECK(ret == 1, "io_uring_submit (write) failed: %s", strerror(-ret));

		ret = io_uring_wait_cqe(&ring, &cqe);
		CHECK(ret >= 0, "io_uring_wait_cqe (write) failed: %s", strerror(-ret));
		CHECK(cqe->res == BLK_SIZE, "write CQE failed: expected %d got %d", BLK_SIZE, cqe->res);

		io_uring_cqe_seen(&ring, cqe);
	}

	io_uring_queue_exit(&ring);
	close(src_fd);
	close(dst_fd);
	return 0;
}
