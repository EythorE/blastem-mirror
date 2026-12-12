/*
 Copyright 2013 Michael Pavone
 This file is part of BlastEm.
 BlastEm is free software distributed under the terms of the GNU General Public License version 3 or greater. See COPYING for full license text.
*/
#include "z80inst.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include "util.h"
#include "disasm.h"

typedef struct {
	uint32_t address_off;
	uint32_t address_end;
	uint8_t *buffer;
} rom_def;

void print_label_def(char *key, tern_val val, uint8_t valtype, void *data)
{
	rom_def *rom = data;
	label_def *label = val.ptrval;
	uint32_t address = label->full_address & 0xFFFFFFF;
	if (address >= rom->address_off && address < rom->address_end) {
		return;
	}
	if (!label->referenced) {
		return;
	}
	if (label->num_labels) {
		for (int i = 0; i < label->num_labels; i++)
		{
			printf(".equ %s, $%X\n", label->labels[i], label->full_address);
		}
	} else {
		printf(".equ ADR_%X, $%X\n", label->full_address, label->full_address);
	}
}

void usage()
{
	puts(
		"Usage: zdis [OPTS] FILE [ADDRESS_DEFS]\n"
		"Disassembles Z80 code\n\n"
		"Options:\n"
		"  -h               Show this text\n"
		"  -l               Format output with labels\n"
		"  -a               In label mode, causes a comment to be appended with the original address\n"
		"  -o               Only start disassembling via addresses provided on command line or via -f flag.\n"
		"  -s STARTOFF      Assume input file starts at address STARTOFF instead of 0\n"
		"  -f ADDRESS_FILE  Read address definitions from ADDRESS_FILE, one per line\n\n"
		"Address definitions have the format ADDRESS[[t]TYPE[COUNT]][=LABEL] where ADDRESS is the address in hex\n"
		"TYPE can be one of the following:\n"
		"  b or y: byte data (y avoids confusion with the hex digits of the address)\n"
		"  w: word data\n"
		"  l: longword data\n"
		"  p: poinger to data\n"
		"  f or s: pointer to function\n"
		"  m: comment, everything following 'm' until an '=' or end of line will be inserted as a comment\n"
		"If TYPE is prefixed by 't', then it defines a table with COUNT entries and COUNT must be provided"
	);
	exit(0);
}

int main(int argc, char ** argv)
{
	long filesize;
	uint8_t *filebuf;
	char disbuf[1024];
	z80inst instbuf;
	uint8_t * cur;
	uint16_t offset = 0;
	char *fname = NULL;
	uint8_t labels = 0;
	uint8_t addr = 0;
	uint8_t only = 0;
	disasm_context *context = create_z80_disasm();
	for(uint8_t opt = 1; opt < argc; ++opt) {
		if (argv[opt][0] == '-') {
			FILE * address_log;
			switch (argv[opt][1])
			{
			case 'h':
				usage();
			case 'l':
				labels = 1;
				break;
			case 'a':
				addr = 1;
				break;
			case 'o':
				only = 1;
				break;
			case 'f':
				opt++;
				if (opt >= argc) {
					fputs("-f must be followed by a filename\n", stderr);
					exit(1);
				}
				address_log = fopen(argv[opt], "r");
				if (!address_log) {
					fprintf(stderr, "Failed to open %s for reading\n", argv[opt]);
					exit(1);
				}
				while (fgets(disbuf, sizeof(disbuf), address_log)) {
				 	if (disbuf[0]) {
						process_address_def(context, disbuf);
					}
				}
				fclose(address_log);
				break;
			case 's':
				opt++;
				if (opt >= argc) {
					fputs("-s must be followed by a start offset in hex\n", stderr);
					exit(1);
				}
				offset = strtol(argv[opt], NULL, 16);
				break;
			}
		} else if (!fname) {
			fname = argv[opt];
		} else {
			process_address_def(context, argv[opt]);
		}
	}
	if (!fname) {
		usage();
	}
	FILE * f = fopen(fname, "rb");
	fseek(f, 0, SEEK_END);
	filesize = ftell(f);
	fseek(f, 0, SEEK_SET);
	filebuf = malloc(filesize);
	fread(filebuf, 1, filesize, f);
	fclose(f);
	uint16_t start = offset;
	uint8_t *encoded, *next;
	uint32_t size;
	if (!only && !offset) {
		defer_disasm(context, 0);
		add_label(context, "start", 0);
		defer_disasm(context, 0x38);
		reference(context, 0x38);
	}
	uint32_t address, address_end = offset + filesize;
	if (address_end > 0xFFFF) {
		address_end = 0xFFFF;
	}
	uint8_t valid_address;
	while(context->deferred) {
		do {
			valid_address = 0;
			address = context->deferred->address;
			label_def *def = (label_def *)context->deferred->dest;
			deferred_addr *tmpd = context->deferred;
			context->deferred = context->deferred->next;
			free(tmpd);

			if (def) {
				visit(context, address);
				if (def->is_pointer) {
					for (uint32_t i = 0; i < def->data_count; i++, address += 2)
					{
						uint32_t masked = address & context->address_mask;
						if (masked < address_end - 2 && masked >= offset) {
							uint32_t target = filebuf[(masked - offset) >> 1] << 8;
							masked++;
							target |= filebuf[(masked - offset) >> 1];
							defer_disasm(context, target);
							reference(context, target);
						}
					}
				}
			} else if (!is_visited(context, address)) {
				uint32_t masked = address & context->address_mask;
				valid_address = masked < address_end && masked >= offset;
			}
		} while (context->deferred && !valid_address);
		if (!valid_address) {
			break;
		}
		for(;;) {
			if ((address - offset) > filesize || is_visited(context, address) || address < offset) {
				break;
			}
			visit(context, address);
			uint8_t *encoded = filebuf + (address - offset);
			uint8_t *next = z80_decode(encoded, &instbuf);
			address += (next-encoded);

			//z80_disasm(&instbuf, disbuf);
			//printf("%X: %s\n", address, disbuf);
			switch (instbuf.op)
			{
			case Z80_JR:
				address += instbuf.immed;
				break;
			case Z80_JRCC:
				reference(context, address + instbuf.immed);
				defer_disasm(context, address + instbuf.immed);
				break;
			case Z80_JP:
				address = instbuf.immed;
				reference(context, address);
				break;
			case Z80_JPCC:
			case Z80_CALL:
			case Z80_CALLCC:
			case Z80_RST:
				reference(context, instbuf.immed);
				defer_disasm(context, instbuf.immed);
				break;
			default:
				if (z80_is_terminal(&instbuf)) {
					address = filesize + 1;
				}
			}
		}
	}
	rom_def rom = {offset, address_end, filebuf};
	if (labels) {
		tern_foreach(context->labels, print_label_def, &rom);
		puts("");
	}
	for (address = offset; address < address_end; address++) {
		if (is_visited(context, address)) {
			if (labels) {
				label_def *label = find_label(context, address);
				if (label) {
					if (label->num_labels) {
						for (int i = 0; i < label->num_labels; i++)
						{
							printf("%s:\n", label->labels[i]);
						}
					} else if (label->referenced) {
						printf("ADR_%X:\n", label->full_address);
					}
					if (label->data_size) {
						uint32_t els_per_line = 16 / label->data_size;
						for (uint32_t i = 0; i < label->data_count;)
						{
							printf("\t.%s ", label->data_size < 2 ? "byte" : label->data_size < 4 ? "word" : "long");
							uint32_t line_start_address = address;
							for (uint32_t j = 0; j < els_per_line && i < label->data_count && address < address_end; i++,j++)
							{
								uint32_t val = filebuf[(address - offset) & context->address_mask];
								const char *fmt = "$%02X";
								if (label->data_size == 2 && address + 1 < address_end) {
									val |= filebuf[(address + 1 - offset) & context->address_mask] << 8;
									if (label->is_pointer) {
										format_label(disbuf, val, context);
										fmt = NULL;
										fputs(disbuf, stdout);
									} else {
										fmt = "$%04X";
									}
								} else if (label->data_size == 4 && address + 3 < address_end) {
									val |= filebuf[(address + 2 - offset) & context->address_mask] << 16;
									val |= filebuf[(address + 3 - offset) & context->address_mask] << 24;
									fmt = "$%08X";
								}
								if (fmt) {
									printf(fmt, val);
								}
								if (j == els_per_line - 1 || i == label->data_count - 1) {
									if (addr && label->comment) {
										printf("\t;%X -- %s\n", line_start_address, label->comment);
									} else if (addr) {
										printf("\t;%X\n", line_start_address);
									} else if (label->comment) {
										printf("\t;%s\n", label->comment);
									} else {
										puts("");
									}
									line_start_address = address + label->data_size;
								} else {
									fputs(", ", stdout);
								}
								address += label->data_size;
							}
						}
					}
				}
				if (!label || !label->data_size) {
					encoded = filebuf + address - offset;
					z80_decode(encoded, &instbuf);
					z80_disasm(&instbuf, disbuf, address);
					if (addr && label && label->comment) {
						printf("\t%s\t;%X -- %s\n", disbuf, address, label->comment);
					} else if (addr) {
						printf("\t%s\t;%X\n", disbuf, address);
					} else if (label && label->comment) {
						printf("\t%s\t;%s\n", disbuf, label->comment);
					} else {
						printf("\t%s\n", disbuf);
					}
				}
			} else {
				encoded = filebuf + address - offset;
				z80_decode(encoded, &instbuf);
				z80_disasm(&instbuf, disbuf, address);
				printf("%X: %s\n", address, disbuf);
			}
		}
	}
	return 0;
}
