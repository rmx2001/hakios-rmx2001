/*
 * dc_chainboot: Zero-dependency static ARM64 patcher for DualCore + XNU on RMX2001 (MT6785T).
 * Mirrors chainboot.py byte-for-byte for Android boot image header v2.
 * Auto-unwraps an already-installed DualCore wrapper so upgrades never double-wrap.
 *
 * Usage:
 *   dc_chainboot extract <boot.img> <out_kernel.raw>
 *   dc_chainboot prepare <image_or_wrapped.bin> <mtkloader.bin> <payload.bin> <out_blob.bin>
 *   dc_chainboot pack    <orig_boot.img> <new_kernel.gz> <out_boot.img>
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHAIN_OFFSET    0x40000u
#define BOOT_MAX_BYTES  (32u * 1024u * 1024u)

static uint32_t rd32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd64(const uint8_t *p)
{
	return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}
static void wr32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v & 0xffu);
	p[1] = (uint8_t)((v >> 8) & 0xffu);
	p[2] = (uint8_t)((v >> 16) & 0xffu);
	p[3] = (uint8_t)((v >> 24) & 0xffu);
}
static void wr64(uint8_t *p, uint64_t v)
{
	wr32(p, (uint32_t)(v & 0xffffffffu));
	wr32(p + 4, (uint32_t)(v >> 32));
}
static uint64_t align_up(uint64_t v, uint64_t a)
{
	return (v + a - 1u) & ~(a - 1u);
}

static uint8_t *read_file(const char *path, size_t *out_len)
{
	FILE *f = fopen(path, "rb");
	if (!f) { perror(path); return NULL; }
	if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
	long sz = ftell(f);
	if (sz < 0) { fclose(f); return NULL; }
	if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
	uint8_t *buf = (uint8_t *)malloc(sz ? (size_t)sz : 1u);
	if (!buf) { fclose(f); return NULL; }
	if (sz > 0 && fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
		free(buf); fclose(f); return NULL;
	}
	fclose(f);
	*out_len = (size_t)sz;
	return buf;
}

static int write_file(const char *path, const uint8_t *buf, size_t len)
{
	FILE *f = fopen(path, "wb");
	if (!f) { perror(path); return -1; }
	if (len > 0 && fwrite(buf, 1, len, f) != len) {
		perror("fwrite"); fclose(f); return -1;
	}
	if (fclose(f) != 0) { perror("fclose"); return -1; }
	return 0;
}

/* Minimal FIPS 180-4 SHA-1 (matches Python hashlib.sha1) */
struct sha1_ctx {
	uint32_t h[5];
	uint64_t bytes;
	uint8_t buf[64];
	size_t used;
};
static uint32_t rol32(uint32_t x, unsigned n) { return (x << n) | (x >> (32u - n)); }
static void sha1_block(struct sha1_ctx *c, const uint8_t *p)
{
	uint32_t w[80];
	for (int i = 0; i < 16; i++)
		w[i] = ((uint32_t)p[i*4] << 24) | ((uint32_t)p[i*4+1] << 16) | ((uint32_t)p[i*4+2] << 8) | p[i*4+3];
	for (int i = 16; i < 80; i++)
		w[i] = rol32(w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);
	uint32_t a=c->h[0], b=c->h[1], cc=c->h[2], d=c->h[3], e=c->h[4];
	for (int i = 0; i < 80; i++) {
		uint32_t f, k;
		if (i < 20)      { f = (b & cc) | ((~b) & d); k = 0x5A827999u; }
		else if (i < 40) { f = b ^ cc ^ d;            k = 0x6ED9EBA1u; }
		else if (i < 60) { f = (b & cc) | (b & d) | (cc & d); k = 0x8F1BBCDCu; }
		else             { f = b ^ cc ^ d;            k = 0xCA62C1D6u; }
		uint32_t t = rol32(a, 5) + f + e + k + w[i];
		e = d; d = cc; cc = rol32(b, 30); b = a; a = t;
	}
	c->h[0]+=a; c->h[1]+=b; c->h[2]+=cc; c->h[3]+=d; c->h[4]+=e;
}
static void sha1_init(struct sha1_ctx *c)
{
	c->h[0]=0x67452301u; c->h[1]=0xEFCDAB89u; c->h[2]=0x98BADCFEu; c->h[3]=0x10325476u; c->h[4]=0xC3D2E1F0u;
	c->bytes=0; c->used=0;
}
static void sha1_update(struct sha1_ctx *c, const uint8_t *data, size_t len)
{
	c->bytes += len;
	while (len) {
		size_t take = 64u - c->used;
		if (take > len) take = len;
		memcpy(c->buf + c->used, data, take);
		c->used += take; data += take; len -= take;
		if (c->used == 64u) { sha1_block(c, c->buf); c->used = 0; }
	}
}
static void sha1_final(struct sha1_ctx *c, uint8_t out[20])
{
	uint64_t bits = c->bytes * 8u;
	uint8_t pad = 0x80u, zero = 0, lenb[8];
	sha1_update(c, &pad, 1);
	while (c->used != 56u) sha1_update(c, &zero, 1);
	for (int i = 0; i < 8; i++) lenb[i] = (uint8_t)((bits >> (56 - i * 8)) & 0xffu);
	sha1_update(c, lenb, 8);
	for (int i = 0; i < 5; i++) {
		out[i*4]   = (uint8_t)(c->h[i] >> 24);
		out[i*4+1] = (uint8_t)(c->h[i] >> 16);
		out[i*4+2] = (uint8_t)(c->h[i] >> 8);
		out[i*4+3] = (uint8_t)(c->h[i]);
	}
}

static int parse_hdr_v2(const uint8_t *d, size_t dlen, uint32_t *page, uint32_t *ksize,
                        uint32_t *rsize, uint32_t *ssize, uint32_t *rdo_size, uint32_t *dtb_size)
{
	if (dlen < 2048 || memcmp(d, "ANDROID!", 8) != 0) {
		fprintf(stderr, "error: not an ANDROID! boot image\n");
		return -1;
	}
	*ksize = rd32(d + 8);
	*rsize = rd32(d + 16);
	*ssize = rd32(d + 24);
	*page  = rd32(d + 36);
	uint32_t hver = rd32(d + 40);
	if (hver != 2u) {
		fprintf(stderr, "error: boot header v%u unsupported (expected v2)\n", hver);
		return -1;
	}
	if (*page < 2048u || (*page & (*page - 1u)) != 0 || dlen < *page) {
		fprintf(stderr, "error: invalid page size %u\n", *page);
		return -1;
	}
	*rdo_size = rd32(d + 1632);
	*dtb_size = rd32(d + 1648);
	uint64_t need = (uint64_t)*page
		+ align_up(*ksize, *page)
		+ align_up(*rsize, *page)
		+ align_up(*ssize, *page)
		+ align_up(*rdo_size, *page)
		+ align_up(*dtb_size, *page);
	if (need > dlen) {
		fprintf(stderr, "error: boot image truncated (need %llu, have %zu)\n",
		        (unsigned long long)need, dlen);
		return -1;
	}
	return 0;
}

static int cmd_extract(const char *boot_path, const char *out_k)
{
	size_t dlen = 0;
	uint8_t *d = read_file(boot_path, &dlen);
	if (!d) return 1;
	uint32_t page, ksize, rsize, ssize, rdo_size, dtb_size;
	if (parse_hdr_v2(d, dlen, &page, &ksize, &rsize, &ssize, &rdo_size, &dtb_size) != 0) {
		free(d); return 1;
	}
	const uint8_t *k = d + page;
	const char *fmt = "RAW";
	if (ksize >= 2 && k[0] == 0x1fu && k[1] == 0x8bu) fmt = "GZIP";
	else if (ksize >= 4 && ((k[0]==0x02 && k[1]==0x21 && k[2]==0x4c && k[3]==0x18) ||
	                        (k[0]==0x04 && k[1]==0x22 && k[2]==0x4d && k[3]==0x18))) fmt = "LZ4";
	if (write_file(out_k, k, ksize) != 0) { free(d); return 1; }
	printf("%s\n", fmt);
	free(d);
	return 0;
}

static int cmd_prepare(const char *img_path, const char *prog_path, const char *pay_path, const char *out_blob)
{
	size_t ilen = 0, plen = 0, ylen = 0;
	uint8_t *ibuf = read_file(img_path, &ilen);
	uint8_t *prog = read_file(prog_path, &plen);
	uint8_t *pay  = read_file(pay_path, &ylen);
	if (!ibuf || !prog || !pay) { free(ibuf); free(prog); free(pay); return 1; }

	if (ilen < 0x40 || memcmp(ibuf + 0x38, "ARM\x64", 4) != 0) {
		fprintf(stderr, "error: Android kernel is not an arm64 Image\n");
		free(ibuf); free(prog); free(pay); return 1;
	}

	/* Auto-unwrap existing DualCore wrapper so re-flashing updates cleanly */
	const uint8_t *image = ibuf;
	size_t image_len = ilen;
	uint64_t r2 = rd64(ibuf + 0x28);
	uint64_t r3 = rd64(ibuf + 0x30);
	if (r2 >= 0x40 && r3 >= CHAIN_OFFSET + 0x40 &&
	    CHAIN_OFFSET + r2 <= ilen && r3 + 4 <= ilen &&
	    memcmp(ibuf + r3, "XNUP", 4) == 0 &&
	    memcmp(ibuf + CHAIN_OFFSET + 0x38, "ARM\x64", 4) == 0) {
		image = ibuf + CHAIN_OFFSET;
		image_len = (size_t)r2;
		fprintf(stderr, "Detected existing DualCore wrapper -> unwrapped original Android Image (%zu bytes)\n", image_len);
	}

	if (plen < 0x40 || memcmp(prog + 0x38, "ARM\x64", 4) != 0 || plen > CHAIN_OFFSET) {
		fprintf(stderr, "error: invalid mtkloader.bin (%zu bytes)\n", plen);
		free(ibuf); free(prog); free(pay); return 1;
	}

	uint64_t linux_image_size = rd64(image + 0x10);
	uint64_t payload_off = CHAIN_OFFSET + align_up(image_len, 16u);
	uint64_t total = CHAIN_OFFSET + linux_image_size;
	if (payload_off + ylen > total) total = payload_off + ylen;

	wr64(prog + 0x10, align_up(total, 0x100000u));
	wr64(prog + 0x28, (uint64_t)image_len);
	wr64(prog + 0x30, ylen ? payload_off : 0u);

	size_t blob_len = ylen ? (size_t)(payload_off + ylen) : (CHAIN_OFFSET + image_len);
	uint8_t *blob = (uint8_t *)calloc(1, blob_len);
	if (!blob) { fprintf(stderr, "error: OOM (%zu bytes)\n", blob_len); free(ibuf); free(prog); free(pay); return 1; }
	memcpy(blob, prog, plen);
	memcpy(blob + CHAIN_OFFSET, image, image_len);
	if (ylen) memcpy(blob + payload_off, pay, ylen);

	int rc = write_file(out_blob, blob, blob_len);
	if (rc == 0)
		printf("blob=%zu prog=%zu Image=%zu payload=%zu payload_off=0x%llx\n",
		       blob_len, plen, image_len, ylen, (unsigned long long)payload_off);
	free(blob); free(ibuf); free(prog); free(pay);
	return rc ? 1 : 0;
}

static void sha1_part(struct sha1_ctx *c, const uint8_t *p, uint32_t len)
{
	uint8_t lb[4];
	sha1_update(c, p, len);
	wr32(lb, len);
	sha1_update(c, lb, 4);
}

static int cmd_pack(const char *orig_path, const char *gz_path, const char *out_path)
{
	size_t dlen = 0, klen = 0;
	uint8_t *d = read_file(orig_path, &dlen);
	uint8_t *nk = read_file(gz_path, &klen);
	if (!d || !nk) { free(d); free(nk); return 1; }

	uint32_t page, ksize, rsize, ssize, rdo_size, dtb_size;
	if (parse_hdr_v2(d, dlen, &page, &ksize, &rsize, &ssize, &rdo_size, &dtb_size) != 0) {
		free(d); free(nk); return 1;
	}
	uint64_t off = page;
	off += align_up(ksize, page);
	const uint8_t *ramdisk = d + off; off += align_up(rsize, page);
	const uint8_t *second  = d + off; off += align_up(ssize, page);
	const uint8_t *rdo     = d + off; off += align_up(rdo_size, page);
	const uint8_t *dtb     = d + off;

	uint64_t out_len = (uint64_t)page
		+ align_up(klen, page)
		+ align_up(rsize, page)
		+ align_up(ssize, page)
		+ align_up(rdo_size, page)
		+ align_up(dtb_size, page);
	if (out_len > BOOT_MAX_BYTES) {
		fprintf(stderr, "error: patched boot.img is %llu bytes, exceeds 32 MiB partition!\n",
		        (unsigned long long)out_len);
		free(d); free(nk); return 1;
	}

	uint8_t *out = (uint8_t *)calloc(1, (size_t)out_len);
	if (!out) { fprintf(stderr, "error: OOM\n"); free(d); free(nk); return 1; }
	memcpy(out, d, page);
	wr32(out + 8, (uint32_t)klen);

	struct sha1_ctx s;
	uint8_t digest[20];
	sha1_init(&s);
	sha1_part(&s, nk, (uint32_t)klen);
	sha1_part(&s, ramdisk, rsize);
	sha1_part(&s, second, ssize);
	sha1_part(&s, rdo, rdo_size);
	sha1_part(&s, dtb, dtb_size);
	sha1_final(&s, digest);
	memset(out + 576, 0, 32);
	memcpy(out + 576, digest, 20);

	uint64_t wo = page;
	memcpy(out + wo, nk, klen);        wo += align_up(klen, page);
	memcpy(out + wo, ramdisk, rsize);  wo += align_up(rsize, page);
	memcpy(out + wo, second, ssize);   wo += align_up(ssize, page);
	memcpy(out + wo, rdo, rdo_size);   wo += align_up(rdo_size, page);
	memcpy(out + wo, dtb, dtb_size);

	int rc = write_file(out_path, out, (size_t)out_len);
	if (rc == 0) printf("%llu\n", (unsigned long long)out_len);
	free(out); free(d); free(nk);
	return rc ? 1 : 0;
}

int main(int argc, char **argv)
{
	if (argc == 4 && strcmp(argv[1], "extract") == 0)
		return cmd_extract(argv[2], argv[3]);
	if (argc == 6 && strcmp(argv[1], "prepare") == 0)
		return cmd_prepare(argv[2], argv[3], argv[4], argv[5]);
	if (argc == 5 && strcmp(argv[1], "pack") == 0)
		return cmd_pack(argv[2], argv[3], argv[4]);
	fprintf(stderr, "usage: dc_chainboot extract|prepare|pack ...\n");
	return 2;
}
