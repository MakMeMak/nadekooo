// SPDX-License-Identifier: GPL-2.0
/*
 * Run with FSCRYPT_TEST_DIR pointing to an unencrypted test directory on
 * ext4 or F2FS. Use a fresh key and directory per case. Only v1 requires
 * CAP_SYS_ADMIN. Set FSCRYPT_TEST_ICE=1 on a vendor inlinecrypt mount
 * or FSCRYPT_TEST_IV_INO=1 on a filesystem with stable inode numbers
 * to require the corresponding optional cases. FSCRYPT_TEST_ESSIV=1
 * also checks AES-128-CBC-ESSIV with CTS filenames for both policies.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fscrypt.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../kselftest.h"

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#endif

#ifndef FSCRYPT_MODE_PRIVATE
#define FSCRYPT_MODE_PRIVATE 127 /* Android vendor ICE */
#endif

struct test_case {
	const char *name;
	int version;
	int contents;
	int flags;
	const char *option;
};

/*
 * A failed reinstall leaves the sample visible under its encoded name.
 * Match only the inode we created in our private test directory.
 */
static int remove_sample(const char *dir, const struct stat *sample)
{
	struct dirent *entry;
	struct stat st;
	DIR *stream;
	int dfd, ret = -1;

	dfd = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
	if (dfd < 0)
		return -1;
	stream = fdopendir(dfd);
	if (!stream) {
		close(dfd);
		return -1;
	}
	while ((entry = readdir(stream))) {
		if (entry->d_ino != sample->st_ino ||
		    fstatat(dfd, entry->d_name, &st, AT_SYMLINK_NOFOLLOW))
			continue;
		if (st.st_dev == sample->st_dev && st.st_ino == sample->st_ino &&
		    S_ISREG(st.st_mode)) {
			ret = unlinkat(dfd, entry->d_name, 0);
			break;
		}
	}
	closedir(stream);
	return ret;
}

static int round_trip(int root, const struct test_case *test)
{
	bool v1 = test->version == FSCRYPT_POLICY_V1;
	bool adiantum = test->contents == FSCRYPT_MODE_ADIANTUM;
	struct fscrypt_get_policy_ex_arg got = {
		.policy_size = sizeof(got.policy),
	};
	struct fscrypt_remove_key_arg remove = { 0 };
	struct fscrypt_get_key_status_arg status = { 0 };
	struct fscrypt_add_key_arg *add;
	struct fscrypt_policy_v1 p1 = {
		.version = FSCRYPT_POLICY_V1,
		.contents_encryption_mode = test->contents,
		.filenames_encryption_mode = FSCRYPT_MODE_AES_256_CTS,
	};
	struct fscrypt_policy_v2 p2 = {
		.version = FSCRYPT_POLICY_V2,
		.contents_encryption_mode = test->contents,
		.filenames_encryption_mode = FSCRYPT_MODE_AES_256_CTS,
	};
	void *policy = v1 ? (void *)&p1 : (void *)&p2;
	size_t size = v1 ? sizeof(p1) : sizeof(p2);
	char dir[] = "fscrypt-XXXXXX";
	unsigned char data[8193], check[sizeof(data)];
	int fd = -1, dfd = -1, result = KSFT_FAIL;
	struct stat sample;
	bool installed = false, created = false, have_sample = false;
	int eviction_error = 0;
	const char *stage = "prepare";

	add = calloc(1, sizeof(*add) + FSCRYPT_MAX_KEY_SIZE);
	if (!add)
		return KSFT_FAIL;
	add->key_spec.type = v1 ? FSCRYPT_KEY_SPEC_TYPE_DESCRIPTOR :
				 FSCRYPT_KEY_SPEC_TYPE_IDENTIFIER;
	add->raw_size = adiantum ? 32 : 64;
	p2.flags = test->flags;
	if (adiantum)
		p2.filenames_encryption_mode = FSCRYPT_MODE_ADIANTUM;
	if (test->contents == FSCRYPT_MODE_AES_128_CBC) {
		p1.filenames_encryption_mode = FSCRYPT_MODE_AES_128_CTS;
		p2.filenames_encryption_mode = FSCRYPT_MODE_AES_128_CTS;
	}
	if (getrandom(add->raw, add->raw_size, 0) != add->raw_size ||
	    getrandom(data, sizeof(data), 0) != sizeof(data))
		goto out;
	if (v1 && getrandom(add->key_spec.u.descriptor,
			    FSCRYPT_KEY_DESCRIPTOR_SIZE, 0) != FSCRYPT_KEY_DESCRIPTOR_SIZE)
		goto out;

	stage = "add test key";
	if (ioctl(root, FS_IOC_ADD_ENCRYPTION_KEY, add)) {
		if (errno == ENOTTY || errno == EOPNOTSUPP ||
		    (v1 && (errno == EPERM || errno == EACCES)))
			result = KSFT_SKIP;
		goto out;
	}
	installed = true;
	remove.key_spec = add->key_spec;
	if (v1)
		memcpy(p1.master_key_descriptor, add->key_spec.u.descriptor,
		       FSCRYPT_KEY_DESCRIPTOR_SIZE);
	else
		memcpy(p2.master_key_identifier, add->key_spec.u.identifier,
		       FSCRYPT_KEY_IDENTIFIER_SIZE);

	stage = "create test directory";
	if (!mkdtemp(dir))
		goto out;
	created = true;
	dfd = open(dir, O_DIRECTORY | O_NOFOLLOW);
	stage = "set policy";
	if (dfd < 0 || ioctl(dfd, FS_IOC_SET_ENCRYPTION_POLICY, policy))
		goto out;
	stage = "write and check inherited policy";
	fd = openat(dfd, "sample", O_CREAT | O_EXCL | O_RDWR, 0600);
	if (fd < 0)
		goto out;
	if (fstat(fd, &sample)) {
		unlinkat(dfd, "sample", 0);
		goto out;
	}
	have_sample = true;
	if (write(fd, data, sizeof(data)) != sizeof(data) ||
	    fsync(fd) || ioctl(fd, FS_IOC_GET_ENCRYPTION_POLICY_EX, &got))
		goto out;
	/* F2FS can add this one flag to a legacy private-mode child. */
	if (v1 && test->contents == FSCRYPT_MODE_PRIVATE)
		got.policy.v1.flags &= ~FSCRYPT_POLICY_FLAG_IV_INO_LBLK_32;
	if (got.policy_size != size || memcmp(&got.policy, policy, size))
		goto out;
	close(fd);
	fd = -1;
	close(dfd);
	dfd = -1;

	stage = "evict test key";
	if (ioctl(root, FS_IOC_REMOVE_ENCRYPTION_KEY, &remove))
		goto out;
	installed = false;
	status.key_spec = remove.key_spec;
	if (ioctl(root, FS_IOC_GET_ENCRYPTION_KEY_STATUS, &status))
		eviction_error = errno;
	else if (remove.removal_status_flags ||
		 status.status != FSCRYPT_KEY_STATUS_ABSENT)
		eviction_error = EBUSY;

	/* Reinstall even after a failed check so the sample can be removed. */
	stage = "restore test key";
	if (!v1)
		memset(&add->key_spec.u, 0, sizeof(add->key_spec.u));
	if (ioctl(root, FS_IOC_ADD_ENCRYPTION_KEY, add))
		goto out;
	installed = true;
	stage = "reopen test directory";
	dfd = open(dir, O_DIRECTORY | O_NOFOLLOW);
	if (dfd < 0)
		goto out;
	if (eviction_error) {
		stage = "check key eviction";
		errno = eviction_error;
		goto out;
	}
	stage = "check original key after reinstall";
	if (ioctl(root, FS_IOC_GET_ENCRYPTION_KEY_STATUS, &status))
		goto out;
	if (status.status != FSCRYPT_KEY_STATUS_PRESENT) {
		errno = ENOKEY;
		goto out;
	}
	stage = "verify restored contents";
	fd = openat(dfd, "sample", O_RDONLY | O_NOFOLLOW);
	if (fd < 0 || read(fd, check, sizeof(check)) != sizeof(check) ||
	    memcmp(check, data, sizeof(data)))
		goto out;
	result = KSFT_PASS;
out:
	if (result != KSFT_PASS)
		ksft_print_msg("%s (errno %d)\n", stage, errno);
	if (fd >= 0)
		close(fd);
	if (dfd >= 0)
		close(dfd);
	if (have_sample && remove_sample(dir, &sample)) {
		ksft_print_msg("Could not remove sample in %s\n", dir);
		result = KSFT_FAIL;
	}
	if (created && rmdir(dir)) {
		ksft_print_msg("Could not remove test directory %s\n", dir);
		result = KSFT_FAIL;
	}
	if (installed && ioctl(root, FS_IOC_REMOVE_ENCRYPTION_KEY, &remove))
		result = KSFT_FAIL;
	explicit_bzero(add->raw, add->raw_size);
	free(add);
	return result;
}

int main(void)
{
	const char *path = getenv("FSCRYPT_TEST_DIR");
	static const struct test_case tests[] = {
		{ "v1 AES", FSCRYPT_POLICY_V1, FSCRYPT_MODE_AES_256_XTS },
		{ "v2 AES", FSCRYPT_POLICY_V2, FSCRYPT_MODE_AES_256_XTS },
		{ "v2 Adiantum", FSCRYPT_POLICY_V2, FSCRYPT_MODE_ADIANTUM,
		  FSCRYPT_POLICY_FLAG_DIRECT_KEY },
		{ "v1 CBC-ESSIV", FSCRYPT_POLICY_V1, FSCRYPT_MODE_AES_128_CBC,
		  0, "FSCRYPT_TEST_ESSIV" },
		{ "v2 CBC-ESSIV", FSCRYPT_POLICY_V2, FSCRYPT_MODE_AES_128_CBC,
		  0, "FSCRYPT_TEST_ESSIV" },
		{ "v1 ICE", FSCRYPT_POLICY_V1, FSCRYPT_MODE_PRIVATE, 0,
		  "FSCRYPT_TEST_ICE" },
		{ "v2 IV32", FSCRYPT_POLICY_V2, FSCRYPT_MODE_AES_256_XTS,
		  FSCRYPT_POLICY_FLAG_IV_INO_LBLK_32, "FSCRYPT_TEST_IV_INO" },
		{ "v2 IV64", FSCRYPT_POLICY_V2, FSCRYPT_MODE_AES_256_XTS,
		  FSCRYPT_POLICY_FLAG_IV_INO_LBLK_64, "FSCRYPT_TEST_IV_INO" },
	};
	const int count = ARRAY_SIZE(tests);
	struct fscrypt_get_policy_ex_arg policy = {
		.policy_size = sizeof(policy.policy),
	};
	int root, i, passed = 0, failed = 0;

	ksft_print_header();
	if (!path)
		ksft_exit_skip("Set FSCRYPT_TEST_DIR on a test filesystem\n");
	if (chdir(path))
		ksft_exit_fail_msg("Cannot enter test directory\n");
	root = open(".", O_DIRECTORY);
	if (root < 0)
		ksft_exit_fail_msg("Cannot open test directory\n");
	if (!ioctl(root, FS_IOC_GET_ENCRYPTION_POLICY_EX, &policy) ||
	    errno != ENODATA)
		ksft_exit_skip("Need an unencrypted directory with fscrypt support\n");

	printf("1..%d\n", count);
	for (i = 0; i < count; i++) {
		const char *option = tests[i].option;

		if (option && (!getenv(option) || strcmp(getenv(option), "1"))) {
			ksft_test_result_skip("Enable %s for %s\n", option, tests[i].name);
			continue;
		}
		switch (round_trip(root, &tests[i])) {
		case KSFT_PASS:
			ksft_test_result_pass("%s\n", tests[i].name);
			passed++;
			break;
		case KSFT_SKIP:
			ksft_test_result_skip("%s unavailable\n", tests[i].name);
			break;
		default:
			ksft_test_result_fail("%s\n", tests[i].name);
			failed++;
		}
	}
	close(root);
	if (failed)
		return KSFT_FAIL;
	return passed ? KSFT_PASS : KSFT_SKIP;
}
