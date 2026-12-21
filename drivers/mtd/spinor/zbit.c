// SPDX-License-Identifier: GPL-2.0

#include <linux/amlogic/aml_spi_mem.h>
#include <linux/iopoll.h>
#include <linux/mtd/spi-nor.h>

#include "core.h"

#define ZBIT_OP_WREN_VOLATILE	0x50
#define ZBIT_SR2_CMP		BIT(6)

static int zbit_nor_write_reg(struct spi_nor *nor, struct spi_mem_op *op)
{
	if (!nor->spimem)
		return spi_nor_controller_ops_write_reg(nor, op->cmd.opcode,
						       op->data.buf.out, op->data.nbytes);

	spi_nor_spimem_setup_op(nor, op, nor->reg_proto);
	return meson_spi_mem_exec_op(nor->spimem, op);
}

static int zb25vq80bxlp_unlock_all(struct spi_nor *nor)
{
	const u8 bp_mask = SR_BP0 | SR_BP1 | SR_BP2;
	const u8 sr1_mask = GENMASK(7, 2);
	struct spi_mem_op wren = SPI_MEM_OP(SPI_MEM_OP_CMD(ZBIT_OP_WREN_VOLATILE, 0),
					  SPI_MEM_OP_NO_ADDR, SPI_MEM_OP_NO_DUMMY,
					  SPI_MEM_OP_NO_DATA);
	struct spi_mem_op wrsr = SPI_NOR_WRSR_OP(nor->bouncebuf, 1);
	u8 *sr = nor->bouncebuf;
	u8 status;
	int ret, read_ret;

	ret = spi_nor_wait_till_ready(nor);
	if (ret)
		return ret;

	ret = spi_nor_read_cr(nor, sr + 1);
	if (ret)
		return ret;

	ret = spi_nor_read_sr(nor, sr);
	if (ret)
		return ret;

	/* CMP reverses the protection map. Keep SR2 and the other SR1 bits. */
	status = *sr & sr1_mask & ~bp_mask;
	if (sr[1] & ZBIT_SR2_CMP)
		status |= bp_mask;
	if ((*sr & sr1_mask) == status)
		return 0;

	/* Clear any previous nonvolatile write enable before sending WRSR. */
	if (*sr & SR_WEL) {
		ret = spi_nor_write_disable(nor);
		if (ret)
			return ret;

		ret = spi_nor_read_sr(nor, sr);
		if (ret)
			return ret;
		if (*sr & SR_WEL)
			return -EIO;
	}

	*sr = status;
	ret = zbit_nor_write_reg(nor, &wren);
	if (ret)
		return ret;

	ret = zbit_nor_write_reg(nor, &wrsr);
	if (ret)
		return ret;

	/* BUSY stays clear during a volatile status-register refresh. */
	ret = read_poll_timeout(spi_nor_read_sr, read_ret,
				read_ret || (*sr & sr1_mask) == status,
				100, 30000, false, nor, sr);
	return read_ret ?: ret;
}

static int zb25vq80bxlp_late_init(struct spi_nor *nor)
{
	nor->params->unlock_all = zb25vq80bxlp_unlock_all;

	return 0;
}

static const struct spi_nor_fixups zb25vq80bxlp_fixups = {
	.late_init = zb25vq80bxlp_late_init,
};

static const struct flash_info zbit_nor_parts[] = {
	{
		.id = SNOR_ID(0x5e, 0x60, 0x14),
		.name = "zb25vq80bxlp",
		.size = SZ_1M,
		.sector_size = SZ_64K,
		.page_size = 256,
		.flags = SPI_NOR_SWP_IS_VOLATILE,
		/* The BFPT omits DWORD 7 and misencodes the page size. */
		.no_sfdp_flags = SPI_NOR_SKIP_SFDP | SECT_4K |
				 SPI_NOR_DUAL_READ | SPI_NOR_QUAD_READ,
		.fixups = &zb25vq80bxlp_fixups,
	},
};

const struct spi_nor_manufacturer spi_nor_zbit = {
	.name = "zbit",
	.parts = zbit_nor_parts,
	.nparts = ARRAY_SIZE(zbit_nor_parts),
};
