/*
 * rsrcpad: a build-host tool for the resource fork of a MacBinary file.
 *
 * The Finder won't launch an app with a resource whose data starts at an
 * odd offset in the fork (error -192, resNotFound). Retro68's Rez packs
 * resource data without padding, so one odd-length resource puts every
 * resource after it at an odd offset.
 *
 *   rsrcpad FILE          adds a zero byte to each odd-length resource,
 *                         so Rez's later packing keeps every one even.
 *   rsrcpad --check FILE  fails if any resource data (or the map) is at
 *                         an odd offset.
 *   rsrcpad --bundle FILE sets the file's bundle bit, which Rez can't, so
 *                         the Finder reads the app's BNDL.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *path;

static void fail(const char *msg)
{
	fprintf(stderr, "rsrcpad: %s: %s\n", path, msg);
	exit(1);
}

static uint32_t get(const unsigned char *p, int n)
{
	uint32_t v = 0;

	while (n--)
		v = v << 8 | *p++;
	return v;
}

static void put(unsigned char *p, int n, uint32_t v)
{
	while (n--) {
		p[n] = v & 0xff;
		v >>= 8;
	}
}

/* MacBinary II's header CRC: CRC-16/XMODEM of the first 124 bytes. */
static uint16_t crc16(const unsigned char *p, size_t n)
{
	uint16_t c = 0;
	int i;

	while (n--) {
		c ^= (uint16_t)(*p++ << 8);
		for (i = 0; i < 8; i++)
			c = c & 0x8000 ? (uint16_t)(c << 1 ^ 0x1021) : (uint16_t)(c << 1);
	}
	return c;
}

static unsigned char *readfile(size_t *len)
{
	FILE *f = fopen(path, "rb");
	unsigned char *buf;
	long n;

	if (!f || fseek(f, 0, SEEK_END) || (n = ftell(f)) < 0 || fseek(f, 0, SEEK_SET))
		fail("can't read");
	buf = malloc((size_t)n + 1);
	if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n)
		fail("can't read");
	fclose(f);
	*len = (size_t)n;
	return buf;
}

static void writefile(const unsigned char *buf, size_t len)
{
	size_t n = strlen(path) + 5;
	char *tmp = malloc(n);
	FILE *f;

	if (!tmp)
		fail("out of memory");
	snprintf(tmp, n, "%s.tmp", path);
	f = fopen(tmp, "wb");
	if (!f || fwrite(buf, 1, len, f) != len || fclose(f) || rename(tmp, path))
		fail("can't write");
	free(tmp);
}

int main(int argc, char **argv)
{
	unsigned char *bin, *fork, *map, *types, *out, *nfork;
	size_t binlen, rsrc, outlen;
	uint32_t datalen, forklen, doff, moff, dlen, mlen, ndlen;
	uint32_t ntypes, t, r, nrefs, off, len;
	int check = argc == 3 && !strcmp(argv[1], "--check");
	int bundle = argc == 3 && !strcmp(argv[1], "--bundle");
	int bad = 0;

	if (argc != 2 + (check || bundle)) {
		fprintf(stderr, "usage: rsrcpad [--check | --bundle] FILE\n");
		return 2;
	}
	path = argv[1 + (check || bundle)];
	bin = readfile(&binlen);
	if (binlen < 128 || bin[0] || get(bin + 124, 2) != crc16(bin, 124))
		fail("not a MacBinary II file");
	if (bundle) {
		/* Byte 73 is the high byte of the Finder flags: hasBundle is
		 * 0x2000. */
		bin[73] |= 0x20;
		put(bin + 124, 2, crc16(bin, 124));
		writefile(bin, binlen);
		return 0;
	}
	datalen = get(bin + 83, 4);
	forklen = get(bin + 87, 4);
	rsrc = 128 + ((size_t)datalen + 127) / 128 * 128;
	if (rsrc + forklen > binlen || forklen < 256)
		fail("bad fork lengths");
	fork = bin + rsrc;
	doff = get(fork, 4);
	moff = get(fork + 4, 4);
	dlen = get(fork + 8, 4);
	mlen = get(fork + 12, 4);
	if (doff < 16 || moff < 16 || mlen < 30 || doff + dlen > forklen || moff + mlen > forklen)
		fail("bad resource fork header");
	map = fork + moff;
	if (get(map + 24, 2) + 2 > mlen)
		fail("bad resource map");
	types = map + get(map + 24, 2);
	ntypes = (get(types, 2) + 1) & 0xffff;
	if (2 + ntypes * 8 > mlen - get(map + 24, 2))
		fail("bad resource map");

	/* Each reference's data is a 4-byte length then the bytes. */
	ndlen = 0;
	for (t = 0; t < ntypes; t++) {
		unsigned char *te = types + 2 + t * 8;

		nrefs = get(te + 4, 2) + 1;
		if ((size_t)(types - map) + get(te + 6, 2) + nrefs * 12 > mlen)
			fail("bad resource map");
		for (r = 0; r < nrefs; r++) {
			unsigned char *ref = types + get(te + 6, 2) + r * 12;

			off = get(ref + 5, 3);
			if (off + 4 > dlen || (len = get(fork + doff + off, 4)) > dlen - off - 4)
				fail("bad resource data offset");
			if (check && (doff + off) % 2) {
				fprintf(stderr, "rsrcpad: %s: '%.4s' %d at odd offset %u\n",
					path, (const char *)te, (int16_t)get(ref, 2), doff + off);
				bad = 1;
			}
			ndlen += 4 + len + len % 2;
		}
	}
	if (check) {
		if (moff % 2) {
			fprintf(stderr, "rsrcpad: %s: resource map at odd offset %u\n", path, moff);
			bad = 1;
		}
		return bad;
	}

	/* New fork: the 256-byte header area, the padded data, then the map. */
	forklen = 256 + ndlen + mlen;
	outlen = rsrc + ((size_t)forklen + 127) / 128 * 128;
	out = calloc(1, outlen);
	if (!out)
		fail("out of memory");
	memcpy(out, bin, rsrc);
	nfork = out + rsrc;
	memcpy(nfork + 16, fork + 16, 240);
	memcpy(nfork + 256 + ndlen, map, mlen);
	map = nfork + 256 + ndlen;
	types = map + get(map + 24, 2);
	ndlen = 0;
	for (t = 0; t < ntypes; t++) {
		unsigned char *te = types + 2 + t * 8;

		nrefs = get(te + 4, 2) + 1;
		for (r = 0; r < nrefs; r++) {
			unsigned char *ref = types + get(te + 6, 2) + r * 12;

			off = get(ref + 5, 3);
			len = get(fork + doff + off, 4);
			memcpy(nfork + 256 + ndlen, fork + doff + off, 4 + len);
			put(nfork + 256 + ndlen, 4, len + len % 2);
			put(ref + 5, 3, ndlen);
			ndlen += 4 + len + len % 2;
		}
	}
	put(nfork, 4, 256);
	put(nfork + 4, 4, 256 + ndlen);
	put(nfork + 8, 4, ndlen);
	put(nfork + 12, 4, mlen);
	put(out + 87, 4, forklen);
	put(out + 124, 2, crc16(out, 124));
	writefile(out, outlen);
	return 0;
}
