/*
 * OURS. The port agent's host-memory verbs: PEEK and POKE read and write
 * the port's own process, not the guest's g_ram (that is READ and WRITE).
 * Addresses are the exe's live addresses; the Debug link has ASLR off, so
 * they are the addresses in goz_pc.map, and tools/portsym.py names them.
 *
 * Every page is checked with VirtualQuery before it is touched, and the
 * copy runs under __try, so a bad address answers ERR instead of
 * crashing. POKE writes only data pages - writable and not executable.
 * Incremental linking leaves Debug code read-write-execute, so "writable"
 * alone would let it patch code.
 */
#ifdef _DEBUG

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "agent.h"

#pragma warning(disable:4996)

#define PEEK_HEX_MAX  0x10000
#define PEEK_FILE_MAX 0x1000000

/* OURS. The address the exe is loaded at; 0x00400000 while ASLR is off. */
unsigned long agent_mem_base(void)
{
	return (unsigned long)(ULONG_PTR)GetModuleHandleA(NULL);
}

/* OURS. Non-zero if every page of [addr, addr+len) is committed and readable (or writable data). */
static int mem_ok(ULONG_PTR addr, size_t len, int write)
{
	ULONG_PTR end = addr + len;

	if(!len || end < addr)
		return 0;
	while(addr < end) {
		MEMORY_BASIC_INFORMATION mbi;
		DWORD p;

		if(!VirtualQuery((LPCVOID)addr, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT)
			return 0;
		p = mbi.Protect & 0xff;
		if(mbi.Protect & PAGE_GUARD)
			return 0;
		if(write ? !(p & (PAGE_READWRITE | PAGE_WRITECOPY))
			: (p == PAGE_NOACCESS || p == PAGE_EXECUTE))
			return 0;
		addr = (ULONG_PTR)mbi.BaseAddress + mbi.RegionSize;
	}
	return 1;
}

/* OURS. memcpy that reports a fault instead of taking the process down. */
static int mem_copy(void *dst, const void *src, size_t len)
{
	__try {
		memcpy(dst, src, len);
	} __except(EXCEPTION_EXECUTE_HANDLER) {
		return 0;
	}
	return 1;
}

/* OURS. PEEK addr=HEX [len=N] [path=FILE] - hex on one body line, or the bytes to FILE. */
void agent_mem_peek(const char *line, AgentReply *r)
{
	unsigned long addr;
	long          len = 1, i;
	char          path[260];
	int           to_file = agent_arg(line, "path", path, sizeof path);
	unsigned char *buf;
	char         *hex;

	if(!agent_arg_hex(line, "addr", &addr)) {
		agent_err(r, "PEEK addr=HEX [len=N] [path=FILE] - a host address (READ is guest RAM)");
		return;
	}
	agent_arg_num(line, "len", &len);
	if(len < 1 || len > (to_file ? PEEK_FILE_MAX : PEEK_HEX_MAX)) {
		agent_err(r, "PEEK len=1..%d%s", to_file ? PEEK_FILE_MAX : PEEK_HEX_MAX, to_file ? "" : " (path= for more)");
		return;
	}
	if(!mem_ok(addr, len, 0)) {
		agent_err(r, "PEEK %08lx len=%ld is not readable memory", addr, len);
		return;
	}
	buf = (unsigned char *)malloc(len);
	if(!buf) {
		agent_err(r, "out of memory");
		return;
	}
	if(!mem_copy(buf, (const void *)(ULONG_PTR)addr, len)) {
		free(buf);
		agent_err(r, "PEEK %08lx faulted", addr);
		return;
	}
	if(to_file) {
		FILE *f = fopen(path, "wb");
		int   ok = f && fwrite(buf, 1, len, f) == (size_t)len;

		if(f && fclose(f))
			ok = 0;
		free(buf);
		if(!ok)
			agent_err(r, "cannot write %s", path);
		else
			agent_ok(r, "PEEK addr=%08lx len=%ld path=%s", addr, len, path);
		return;
	}
	hex = (char *)malloc(len * 2 + 1);
	if(!hex) {
		free(buf);
		agent_err(r, "out of memory");
		return;
	}
	for(i = 0; i < len; i++)
		sprintf(hex + i * 2, "%02x", buf[i]);
	agent_text(r, hex);
	free(hex);
	free(buf);
	agent_ok(r, "PEEK addr=%08lx len=%ld", addr, len);
}

/* OURS. POKE addr=HEX hex=BYTES - into writable data pages only. */
void agent_mem_poke(const char *line, AgentReply *r)
{
	unsigned long addr, v;
	size_t        cap = strlen(line) + 1, n, i;
	char         *hex = (char *)malloc(cap);
	unsigned char *buf = NULL;
	char          two[3] = { 0, 0, 0 };

	if(!hex || !agent_arg_hex(line, "addr", &addr) || !agent_arg(line, "hex", hex, (int)cap)
		|| !(n = strlen(hex)) || n % 2) {
		free(hex);
		agent_err(r, "POKE addr=HEX hex=BYTES - a host address (WRITE is guest RAM)");
		return;
	}
	buf = (unsigned char *)malloc(n / 2);
	for(i = 0; buf && i < n; i += 2) {
		two[0] = hex[i];
		two[1] = hex[i + 1];
		if(!agent_parse_hex(two, &v)) {
			agent_err(r, "hex= is not hex at %u", (unsigned)i);
			goto done;
		}
		buf[i / 2] = (unsigned char)v;
	}
	if(!buf)
		agent_err(r, "out of memory");
	else if(!mem_ok(addr, n / 2, 1))
		agent_err(r, "POKE %08lx len=%u is not writable memory", addr, (unsigned)(n / 2));
	else if(!mem_copy((void *)(ULONG_PTR)addr, buf, n / 2))
		agent_err(r, "POKE %08lx faulted", addr);
	else
		agent_ok(r, "POKE addr=%08lx len=%u", addr, (unsigned)(n / 2));
done:
	free(buf);
	free(hex);
}

#endif
