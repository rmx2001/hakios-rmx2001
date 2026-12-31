/*
 * tsboot: Allocate XNU system-proxy persona (PERSONA_SYSTEM_PROXY = 6, UID 99)
 * before launchd starts so iOS 16.5 launchd stops reporting:
 *   "Unable to find persona with type 6: 3 - No such process"
 * and TrollStore / CoreServices proxy installs can use persona 99 natively.
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

#define SYS_persona_nr          494
#define PERSONA_SYSTEM_PROXY    6
#define PERSONA_INFO_V2         2
#define PERSONA_OP_ALLOC        1
#define PERSONA_OP_FIND_BY_TYPE 9

struct kpersona_info_abi {
	uint32_t persona_info_version;
	uint32_t persona_id;
	int32_t  persona_type;
	uint32_t persona_gid;
	uint32_t persona_ngroups;
	uint32_t persona_groups[16];
	uint32_t persona_gmuid;
	char     persona_name[256];
	uint32_t persona_uid;
} __attribute__((packed));

_Static_assert(sizeof(struct kpersona_info_abi) == 348, "kpersona_info ABI must be 348 bytes");

int
main(void)
{
	uint32_t ids[8];
	size_t n = 8;
	int rc;

	memset(ids, 0, sizeof(ids));
	struct kpersona_info_abi q;
	memset(&q, 0, sizeof(q));
	q.persona_info_version = PERSONA_INFO_V2;
	q.persona_type = PERSONA_SYSTEM_PROXY;
	rc = syscall(SYS_persona_nr, PERSONA_OP_FIND_BY_TYPE, 0, &q, ids, &n, NULL);
	if (rc == 0 && n > 0) {
		printf("!tsboot: system-proxy persona already exists (id=%u, count=%zu)\n", ids[0], n);
		return 0;
	}

	struct kpersona_info_abi info;
	memset(&info, 0, sizeof(info));
	info.persona_info_version = PERSONA_INFO_V2;
	info.persona_type = PERSONA_SYSTEM_PROXY;
	info.persona_uid = 501;
	strlcpy(info.persona_name, "system_proxy", sizeof(info.persona_name));

	uint32_t out_id = 0;
	rc = syscall(SYS_persona_nr, PERSONA_OP_ALLOC, 0, &info, &out_id, NULL, NULL);
	if (rc != 0) {
		printf("!tsboot: kpersona_alloc(type=6, uid=501) failed rc=%d errno=%d\n", rc, errno);
		return 1;
	}
	printf("!tsboot: allocated system-proxy persona id=%u (type=6, uid=501)\n", out_id);
	return 0;
}
