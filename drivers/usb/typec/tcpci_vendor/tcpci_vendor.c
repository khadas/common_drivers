// SPDX-License-Identifier: GPL-2.0+
/*
 * Copyright 2015-2017 Google, Inc
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 *
 * USB Type-C Port Controller Interface.
 *
 * Vendored copy of drivers/usb/typec/tcpm/tcpci.c.  Keep it in sync with the
 * GKI release the product ships with; the functional differences are marked
 * "VENDOR DEVIATION" below.
 */

#include <linux/bitfield.h>
#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/interrupt.h>
#include <linux/property.h>
#include <linux/regmap.h>
#include <linux/workqueue.h>
#include <linux/usb/pd.h>
#include <linux/usb/tcpci.h>
#include <linux/usb/tcpm.h>
#include <linux/usb/typec.h>

#include "tcpci_vendor.h"

#define	PD_RETRY_COUNT_DEFAULT			3
#define	PD_RETRY_COUNT_3_0_OR_HIGHER		2
#define	AUTO_DISCHARGE_DEFAULT_THRESHOLD_MV	3500
#define	VSINKPD_MIN_IR_DROP_MV			750
#define	VSRC_NEW_MIN_PERCENT			95
#define	VSRC_VALID_MIN_MV			500
#define	VPPS_NEW_MIN_PERCENT			95
#define	VPPS_VALID_MIN_MV			100
#define	VSINKDISCONNECT_PD_MIN_PERCENT		90
#define	VPPS_SHUTDOWN_MIN_PERCENT		85

struct tcpci {
	struct device *dev;

	struct tcpm_port *port;

	struct regmap *regmap;
	unsigned int alert_mask;

	bool controls_vbus;

	struct tcpc_dev tcpc;
	struct tcpci_data *data;

	/*
	 * VENDOR DEVIATION: set from meson_tcpci_init(), consumed by
	 * meson_tcpci_get_vbus().  See meson_tcpci_get_vbus().
	 */
	bool probe_vbus_absent;

	/*
	 * VENDOR DEVIATION #3: PD session restart for a VBUS powered sink whose
	 * source never answers.  See tcpci_pd_retry_work_fn().
	 */
	struct delayed_work pd_retry_work;
	bool waiting_src_cap;
	bool pd_rx_seen;
	int pd_retry_left;
};

struct tcpm_port *meson_tcpci_get_tcpm_port(struct tcpci *tcpci)
{
	return tcpci->port;
}

static inline struct tcpci *tcpc_to_tcpci(struct tcpc_dev *tcpc)
{
	return container_of(tcpc, struct tcpci, tcpc);
}

static int tcpci_read16(struct tcpci *tcpci, unsigned int reg, u16 *val)
{
	return regmap_raw_read(tcpci->regmap, reg, val, sizeof(u16));
}

static int tcpci_write16(struct tcpci *tcpci, unsigned int reg, u16 val)
{
	return regmap_raw_write(tcpci->regmap, reg, &val, sizeof(u16));
}

static int tcpci_set_cc(struct tcpc_dev *tcpc, enum typec_cc_status cc)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);
	bool vconn_pres;
	enum typec_cc_polarity polarity = TYPEC_POLARITY_CC1;
	unsigned int reg;
	int ret;

	ret = regmap_read(tcpci->regmap, TCPC_POWER_STATUS, &reg);
	if (ret < 0)
		return ret;

	vconn_pres = !!(reg & TCPC_POWER_STATUS_VCONN_PRES);
	if (vconn_pres) {
		ret = regmap_read(tcpci->regmap, TCPC_TCPC_CTRL, &reg);
		if (ret < 0)
			return ret;

		if (reg & TCPC_TCPC_CTRL_ORIENTATION)
			polarity = TYPEC_POLARITY_CC2;
	}

	switch (cc) {
	case TYPEC_CC_RA:
		reg = (FIELD_PREP(TCPC_ROLE_CTRL_CC1, TCPC_ROLE_CTRL_CC_RA)
		       | FIELD_PREP(TCPC_ROLE_CTRL_CC2, TCPC_ROLE_CTRL_CC_RA));
		break;
	case TYPEC_CC_RD:
		reg = (FIELD_PREP(TCPC_ROLE_CTRL_CC1, TCPC_ROLE_CTRL_CC_RD)
		       | FIELD_PREP(TCPC_ROLE_CTRL_CC2, TCPC_ROLE_CTRL_CC_RD));
		break;
	case TYPEC_CC_RP_DEF:
		reg = (FIELD_PREP(TCPC_ROLE_CTRL_CC1, TCPC_ROLE_CTRL_CC_RP)
		       | FIELD_PREP(TCPC_ROLE_CTRL_CC2, TCPC_ROLE_CTRL_CC_RP)
		       | FIELD_PREP(TCPC_ROLE_CTRL_RP_VAL,
				    TCPC_ROLE_CTRL_RP_VAL_DEF));
		break;
	case TYPEC_CC_RP_1_5:
		reg = (FIELD_PREP(TCPC_ROLE_CTRL_CC1, TCPC_ROLE_CTRL_CC_RP)
		       | FIELD_PREP(TCPC_ROLE_CTRL_CC2, TCPC_ROLE_CTRL_CC_RP)
		       | FIELD_PREP(TCPC_ROLE_CTRL_RP_VAL,
				    TCPC_ROLE_CTRL_RP_VAL_1_5));
		break;
	case TYPEC_CC_RP_3_0:
		reg = (FIELD_PREP(TCPC_ROLE_CTRL_CC1, TCPC_ROLE_CTRL_CC_RP)
		       | FIELD_PREP(TCPC_ROLE_CTRL_CC2, TCPC_ROLE_CTRL_CC_RP)
		       | FIELD_PREP(TCPC_ROLE_CTRL_RP_VAL,
				    TCPC_ROLE_CTRL_RP_VAL_3_0));
		break;
	case TYPEC_CC_OPEN:
	default:
		reg = (FIELD_PREP(TCPC_ROLE_CTRL_CC1, TCPC_ROLE_CTRL_CC_OPEN)
		       | FIELD_PREP(TCPC_ROLE_CTRL_CC2, TCPC_ROLE_CTRL_CC_OPEN));
		break;
	}

	if (vconn_pres) {
		if (polarity == TYPEC_POLARITY_CC2) {
			reg &= ~TCPC_ROLE_CTRL_CC1;
			reg |= FIELD_PREP(TCPC_ROLE_CTRL_CC1, TCPC_ROLE_CTRL_CC_OPEN);
		} else {
			reg &= ~TCPC_ROLE_CTRL_CC2;
			reg |= FIELD_PREP(TCPC_ROLE_CTRL_CC2, TCPC_ROLE_CTRL_CC_OPEN);
		}
	}

	ret = regmap_write(tcpci->regmap, TCPC_ROLE_CTRL, reg);
	if (ret < 0)
		return ret;

	return 0;
}

static int tcpci_apply_rc(struct tcpc_dev *tcpc, enum typec_cc_status cc,
			  enum typec_cc_polarity polarity)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);
	unsigned int reg;
	int ret;

	ret = regmap_read(tcpci->regmap, TCPC_ROLE_CTRL, &reg);
	if (ret < 0)
		return ret;

	/*
	 * APPLY_RC state is when ROLE_CONTROL.CC1 != ROLE_CONTROL.CC2 and vbus autodischarge on
	 * disconnect is disabled. Bail out when ROLE_CONTROL.CC1 != ROLE_CONTROL.CC2.
	 */
	if (FIELD_GET(TCPC_ROLE_CTRL_CC2, reg) != FIELD_GET(TCPC_ROLE_CTRL_CC1, reg))
		return 0;

	return regmap_update_bits(tcpci->regmap, TCPC_ROLE_CTRL, polarity == TYPEC_POLARITY_CC1 ?
				  TCPC_ROLE_CTRL_CC2 : TCPC_ROLE_CTRL_CC1,
				  TCPC_ROLE_CTRL_CC_OPEN);
}

static int tcpci_start_toggling(struct tcpc_dev *tcpc,
				enum typec_port_type port_type,
				enum typec_cc_status cc)
{
	int ret;
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);
	unsigned int reg = TCPC_ROLE_CTRL_DRP;

	if (port_type != TYPEC_PORT_DRP)
		return -EOPNOTSUPP;

	/* Handle vendor drp toggling */
	if (tcpci->data->start_drp_toggling) {
		ret = tcpci->data->start_drp_toggling(tcpci, tcpci->data, cc);
		if (ret < 0)
			return ret;
	}

	switch (cc) {
	default:
	case TYPEC_CC_RP_DEF:
		reg |= FIELD_PREP(TCPC_ROLE_CTRL_RP_VAL,
				  TCPC_ROLE_CTRL_RP_VAL_DEF);
		break;
	case TYPEC_CC_RP_1_5:
		reg |= FIELD_PREP(TCPC_ROLE_CTRL_RP_VAL,
				  TCPC_ROLE_CTRL_RP_VAL_1_5);
		break;
	case TYPEC_CC_RP_3_0:
		reg |= FIELD_PREP(TCPC_ROLE_CTRL_RP_VAL,
				  TCPC_ROLE_CTRL_RP_VAL_3_0);
		break;
	}

	if (cc == TYPEC_CC_RD)
		reg |= (FIELD_PREP(TCPC_ROLE_CTRL_CC1, TCPC_ROLE_CTRL_CC_RD)
			| FIELD_PREP(TCPC_ROLE_CTRL_CC2, TCPC_ROLE_CTRL_CC_RD));
	else
		reg |= (FIELD_PREP(TCPC_ROLE_CTRL_CC1, TCPC_ROLE_CTRL_CC_RP)
			| FIELD_PREP(TCPC_ROLE_CTRL_CC2, TCPC_ROLE_CTRL_CC_RP));
	ret = regmap_write(tcpci->regmap, TCPC_ROLE_CTRL, reg);
	if (ret < 0)
		return ret;
	return regmap_write(tcpci->regmap, TCPC_COMMAND,
			    TCPC_CMD_LOOK4CONNECTION);
}

static int tcpci_get_cc(struct tcpc_dev *tcpc,
			enum typec_cc_status *cc1, enum typec_cc_status *cc2)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);
	unsigned int reg, role_control;
	int ret;

	ret = regmap_read(tcpci->regmap, TCPC_ROLE_CTRL, &role_control);
	if (ret < 0)
		return ret;

	ret = regmap_read(tcpci->regmap, TCPC_CC_STATUS, &reg);
	if (ret < 0)
		return ret;

	*cc1 = tcpci_to_typec_cc(FIELD_GET(TCPC_CC_STATUS_CC1, reg),
				 reg & TCPC_CC_STATUS_TERM ||
				 tcpc_presenting_rd(role_control, CC1));
	*cc2 = tcpci_to_typec_cc(FIELD_GET(TCPC_CC_STATUS_CC2, reg),
				 reg & TCPC_CC_STATUS_TERM ||
				 tcpc_presenting_rd(role_control, CC2));

	return 0;
}

static int tcpci_set_polarity(struct tcpc_dev *tcpc,
			      enum typec_cc_polarity polarity)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);
	unsigned int reg, old;
	int ret;
	enum typec_cc_status cc1, cc2;

	/* Obtain Rp setting from role control */
	ret = regmap_read(tcpci->regmap, TCPC_ROLE_CTRL, &reg);
	if (ret < 0)
		return ret;
	old = reg;

	ret = tcpci_get_cc(tcpc, &cc1, &cc2);
	if (ret < 0)
		return ret;

	/*
	 * When port has drp toggling enabled, ROLE_CONTROL would only have the initial
	 * terminations for the toggling and does not indicate the final cc
	 * terminations when ConnectionResult is 0 i.e. drp toggling stops and
	 * the connection is resolved. Infer port role from TCPC_CC_STATUS based on the
	 * terminations seen. The port role is then used to set the cc terminations.
	 */
	if (reg & TCPC_ROLE_CTRL_DRP) {
		/* Disable DRP for the OPEN setting to take effect */
		reg = reg & ~TCPC_ROLE_CTRL_DRP;

		if (polarity == TYPEC_POLARITY_CC2) {
			reg &= ~TCPC_ROLE_CTRL_CC2;
			/* Local port is source */
			if (cc2 == TYPEC_CC_RD)
				/* Role control would have the Rp setting when DRP was enabled */
				reg |= FIELD_PREP(TCPC_ROLE_CTRL_CC2, TCPC_ROLE_CTRL_CC_RP);
			else
				reg |= FIELD_PREP(TCPC_ROLE_CTRL_CC2, TCPC_ROLE_CTRL_CC_RD);
		} else {
			reg &= ~TCPC_ROLE_CTRL_CC1;
			/* Local port is source */
			if (cc1 == TYPEC_CC_RD)
				/* Role control would have the Rp setting when DRP was enabled */
				reg |= FIELD_PREP(TCPC_ROLE_CTRL_CC1, TCPC_ROLE_CTRL_CC_RP);
			else
				reg |= FIELD_PREP(TCPC_ROLE_CTRL_CC1, TCPC_ROLE_CTRL_CC_RD);
		}
	}

	if (polarity == TYPEC_POLARITY_CC2) {
		reg &= ~TCPC_ROLE_CTRL_CC1;
		reg |= FIELD_PREP(TCPC_ROLE_CTRL_CC1, TCPC_ROLE_CTRL_CC_OPEN);
	} else {
		reg &= ~TCPC_ROLE_CTRL_CC2;
		reg |= FIELD_PREP(TCPC_ROLE_CTRL_CC2, TCPC_ROLE_CTRL_CC_OPEN);
	}

	/*
	 * VENDOR DEVIATION: never let this write take away the only Rd.
	 *
	 * tcpm_reset_port() polarises the port back to CC1 unconditionally, also
	 * when the cable sits on CC2 (reverse plug).  The branch above then
	 * clears CC2 - the very line that carries Rd - and writes OPEN into it,
	 * so both lines end up OPEN and the sink looks detached to the source.
	 * A source that removes VBUS on detach cuts the rail this board is
	 * powered from: the shutdown is interrupted by a brown-out and the board
	 * cold boots instead of powering off.
	 *
	 * Measured on this board with one charger and one cable, only the plug
	 * orientation differing: reverse plug logged "role_ctrl 0x0f" (CC1 and
	 * CC2 both OPEN) and CC jumped 1.69 V -> 3.18 V, VBUS collapsed 13 ms
	 * later and BL2 started 340 ms after that; normal plug logged
	 * "role_ctrl 0x0e" (CC1 still RD), VBUS stayed at 12 V and "reboot:
	 * Power down" completed.
	 *
	 * For a sink an extra Rd is harmless, a missing one is fatal, so the
	 * line that held the Rd keeps it.
	 */
	if (FIELD_GET(TCPC_ROLE_CTRL_CC1, reg) != TCPC_ROLE_CTRL_CC_RD &&
	    FIELD_GET(TCPC_ROLE_CTRL_CC2, reg) != TCPC_ROLE_CTRL_CC_RD) {
		if (FIELD_GET(TCPC_ROLE_CTRL_CC1, old) == TCPC_ROLE_CTRL_CC_RD)
			reg = (reg & ~TCPC_ROLE_CTRL_CC1) |
			      FIELD_PREP(TCPC_ROLE_CTRL_CC1, TCPC_ROLE_CTRL_CC_RD);
		else if (FIELD_GET(TCPC_ROLE_CTRL_CC2, old) == TCPC_ROLE_CTRL_CC_RD)
			reg = (reg & ~TCPC_ROLE_CTRL_CC2) |
			      FIELD_PREP(TCPC_ROLE_CTRL_CC2, TCPC_ROLE_CTRL_CC_RD);
	}
	ret = regmap_write(tcpci->regmap, TCPC_ROLE_CTRL, reg);
	if (ret < 0)
		return ret;

	/* Low frequency (attach / detach / reset only), kept for verification. */
	dev_info(tcpci->dev, "role_ctrl 0x%02x after polarity %s\n", reg,
		 polarity == TYPEC_POLARITY_CC2 ? "CC2" : "CC1");

	return regmap_write(tcpci->regmap, TCPC_TCPC_CTRL,
			   (polarity == TYPEC_POLARITY_CC2) ?
			   TCPC_TCPC_CTRL_ORIENTATION : 0);
}

static int tcpci_set_orientation(struct tcpc_dev *tcpc,
				 enum typec_orientation orientation)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);
	unsigned int reg;

	switch (orientation) {
	case TYPEC_ORIENTATION_NONE:
		/* We can't put a single output into high impedance */
		fallthrough;
	case TYPEC_ORIENTATION_NORMAL:
		reg = TCPC_CONFIG_STD_OUTPUT_ORIENTATION_NORMAL;
		break;
	case TYPEC_ORIENTATION_REVERSE:
		reg = TCPC_CONFIG_STD_OUTPUT_ORIENTATION_FLIPPED;
		break;
	}

	return regmap_update_bits(tcpci->regmap, TCPC_CONFIG_STD_OUTPUT,
				  TCPC_CONFIG_STD_OUTPUT_ORIENTATION_MASK, reg);
}

static void tcpci_set_partner_usb_comm_capable(struct tcpc_dev *tcpc, bool capable)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);

	if (tcpci->data->set_partner_usb_comm_capable)
		tcpci->data->set_partner_usb_comm_capable(tcpci, tcpci->data, capable);
}

static int tcpci_set_vconn(struct tcpc_dev *tcpc, bool enable)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);
	int ret;

	/* Handle vendor set vconn */
	if (tcpci->data->set_vconn) {
		ret = tcpci->data->set_vconn(tcpci, tcpci->data, enable);
		if (ret < 0)
			return ret;
	}

	return regmap_update_bits(tcpci->regmap, TCPC_POWER_CTRL,
				TCPC_POWER_CTRL_VCONN_ENABLE,
				enable ? TCPC_POWER_CTRL_VCONN_ENABLE : 0);
}

static int tcpci_enable_auto_vbus_discharge(struct tcpc_dev *dev, bool enable)
{
	struct tcpci *tcpci = tcpc_to_tcpci(dev);
	int ret;

	ret = regmap_update_bits(tcpci->regmap, TCPC_POWER_CTRL, TCPC_POWER_CTRL_AUTO_DISCHARGE,
				 enable ? TCPC_POWER_CTRL_AUTO_DISCHARGE : 0);
	return ret;
}

static int tcpci_set_auto_vbus_discharge_threshold(struct tcpc_dev *dev, enum typec_pwr_opmode mode,
						   bool pps_active, u32 requested_vbus_voltage_mv,
						   u32 apdo_min_voltage_mv)
{
	struct tcpci *tcpci = tcpc_to_tcpci(dev);
	unsigned int pwr_ctrl, threshold = 0;
	int ret;

	/*
	 * Indicates that vbus is going to go away due PR_SWAP, hard reset etc.
	 * Do not discharge vbus here.
	 */
	if (requested_vbus_voltage_mv == 0)
		goto write_thresh;

	ret = regmap_read(tcpci->regmap, TCPC_POWER_CTRL, &pwr_ctrl);
	if (ret < 0)
		return ret;

	if (pwr_ctrl & TCPC_FAST_ROLE_SWAP_EN) {
		/* To prevent disconnect when the source is fast role swap is capable. */
		threshold = AUTO_DISCHARGE_DEFAULT_THRESHOLD_MV;
	} else if (mode == TYPEC_PWR_MODE_PD) {
		if (pps_active)
			/*
			 * To prevent disconnect when the source is in Current Limit Mode.
			 * Set the threshold to the lowest possible voltage vPpsShutdown (min)
			 */
			threshold = VPPS_SHUTDOWN_MIN_PERCENT * apdo_min_voltage_mv / 100 -
				    VSINKPD_MIN_IR_DROP_MV;
		else
			threshold = ((VSRC_NEW_MIN_PERCENT * requested_vbus_voltage_mv / 100) -
				     VSRC_VALID_MIN_MV - VSINKPD_MIN_IR_DROP_MV) *
				     VSINKDISCONNECT_PD_MIN_PERCENT / 100;
	} else {
		/* 3.5V for non-pd sink */
		threshold = AUTO_DISCHARGE_DEFAULT_THRESHOLD_MV;
	}

	threshold = threshold / TCPC_VBUS_SINK_DISCONNECT_THRESH_LSB_MV;

	if (threshold > TCPC_VBUS_SINK_DISCONNECT_THRESH_MAX)
		return -EINVAL;

write_thresh:
	return tcpci_write16(tcpci, TCPC_VBUS_SINK_DISCONNECT_THRESH, threshold);
}

static int tcpci_enable_frs(struct tcpc_dev *dev, bool enable)
{
	struct tcpci *tcpci = tcpc_to_tcpci(dev);
	int ret;

	/* To prevent disconnect during FRS, set disconnect threshold to 3.5V */
	ret = tcpci_write16(tcpci, TCPC_VBUS_SINK_DISCONNECT_THRESH, enable ? 0 : 0x8c);
	if (ret < 0)
		return ret;

	ret = regmap_update_bits(tcpci->regmap, TCPC_POWER_CTRL, TCPC_FAST_ROLE_SWAP_EN, enable ?
				 TCPC_FAST_ROLE_SWAP_EN : 0);

	return ret;
}

static void tcpci_frs_sourcing_vbus(struct tcpc_dev *dev)
{
	struct tcpci *tcpci = tcpc_to_tcpci(dev);

	if (tcpci->data->frs_sourcing_vbus)
		tcpci->data->frs_sourcing_vbus(tcpci, tcpci->data);
}

static void tcpci_check_contaminant(struct tcpc_dev *dev)
{
	struct tcpci *tcpci = tcpc_to_tcpci(dev);

	if (tcpci->data->check_contaminant)
		tcpci->data->check_contaminant(tcpci, tcpci->data);
}

static int tcpci_set_bist_data(struct tcpc_dev *tcpc, bool enable)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);

	return regmap_update_bits(tcpci->regmap, TCPC_TCPC_CTRL, TCPC_TCPC_CTRL_BIST_TM,
				 enable ? TCPC_TCPC_CTRL_BIST_TM : 0);
}

static int tcpci_set_roles(struct tcpc_dev *tcpc, bool attached,
			   enum typec_role role, enum typec_data_role data)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);
	unsigned int reg;
	int ret;

	reg = FIELD_PREP(TCPC_MSG_HDR_INFO_REV, PD_REV20);
	if (role == TYPEC_SOURCE)
		reg |= TCPC_MSG_HDR_INFO_PWR_ROLE;
	if (data == TYPEC_HOST)
		reg |= TCPC_MSG_HDR_INFO_DATA_ROLE;
	ret = regmap_write(tcpci->regmap, TCPC_MSG_HDR_INFO, reg);
	if (ret < 0)
		return ret;

	return 0;
}

static int tcpci_set_pd_rx(struct tcpc_dev *tcpc, bool enable)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);
	unsigned int reg = 0;
	int ret;

	if (enable) {
		reg = TCPC_RX_DETECT_SOP | TCPC_RX_DETECT_HARD_RESET;
		if (tcpci->data->cable_comm_capable)
			reg |= TCPC_RX_DETECT_SOP1;
	}
	ret = regmap_write(tcpci->regmap, TCPC_RX_DETECT, reg);
	if (ret < 0)
		return ret;

	return 0;
}

static int tcpci_read_vbus(struct tcpci *tcpci)
{
	unsigned int reg;
	int ret;

	ret = regmap_read(tcpci->regmap, TCPC_POWER_STATUS, &reg);
	if (ret < 0)
		return ret;

	return !!(reg & TCPC_POWER_STATUS_VBUS_PRES);
}

/*
 * VENDOR DEVIATION #1 (the VBUS sample tcpm_init() takes).
 *
 * tcpm_init() calls ->init() and then samples VBUS exactly once:
 *
 *	if (port->vbus_present)
 *		port->vbus_never_low = true;
 *
 * On a bus powered board the adapter is often already attached when we boot,
 * so that sample is true and vbus_never_low gets latched.  When the source
 * then fails to deliver Source_Capabilities within tSinkWaitCap,
 * SNK_WAIT_CAPABILITIES takes the "vbus_never_low" branch and starts with a
 * soft reset instead of the non-destructive SNK_WAIT_CAPABILITIES_TIMEOUT
 * (Get_Source_Cap retry) path.  A soft reset that is not answered escalates to
 * a hard reset, the source removes VBUS for tSrcRecover, and since this port
 * is itself running from VBUS the board power cycles.
 *
 * Report VBUS as absent for that single sample only, so tcpm keeps
 * vbus_never_low clear and stays on its own non-destructive path.  The window
 * is exact: ->init() runs immediately before the sample inside tcpm_init().
 *
 * The real level is fed back afterwards by the callers listed at
 * meson_tcpci_resync_vbus(), once tcpm_init() has released port->lock.
 */
static int tcpci_get_vbus(struct tcpc_dev *tcpc)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);

	if (tcpci->probe_vbus_absent) {
		tcpci->probe_vbus_absent = false;
		return 0;
	}

	return tcpci_read_vbus(tcpci);
}

/*
 * Feed the real VBUS level back to tcpm after a tcpm_init() that ran with the
 * sample suppressed.  This must not happen before tcpm_init() returns: it
 * queues the TCPM_VBUS_EVENT work, which takes port->lock and calls
 * ->get_vbus() again.  _tcpm_pd_vbus_on() only sets vbus_present, it never
 * sets vbus_never_low, so the guard above stays effective.
 */
void meson_tcpci_resync_vbus(struct tcpci *tcpci)
{
	if (!tcpci->port)
		return;

	tcpci->probe_vbus_absent = false;
	tcpm_vbus_change(tcpci->port);
}

static bool tcpci_is_vbus_vsafe0v(struct tcpc_dev *tcpc)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);
	unsigned int reg;
	int ret;

	ret = regmap_read(tcpci->regmap, TCPC_EXTENDED_STATUS, &reg);
	if (ret < 0)
		return false;

	return !!(reg & TCPC_EXTENDED_STATUS_VSAFE0V);
}

static int tcpci_set_vbus(struct tcpc_dev *tcpc, bool source, bool sink)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);
	int ret;

	if (tcpci->data->set_vbus) {
		ret = tcpci->data->set_vbus(tcpci, tcpci->data, source, sink);
		/* Bypass when ret > 0 */
		if (ret != 0)
			return ret < 0 ? ret : 0;
	}

	/* Disable both source and sink first before enabling anything */

	if (!source) {
		ret = regmap_write(tcpci->regmap, TCPC_COMMAND,
				   TCPC_CMD_DISABLE_SRC_VBUS);
		if (ret < 0)
			return ret;
	}

	if (!sink) {
		ret = regmap_write(tcpci->regmap, TCPC_COMMAND,
				   TCPC_CMD_DISABLE_SINK_VBUS);
		if (ret < 0)
			return ret;
	}

	if (source) {
		ret = regmap_write(tcpci->regmap, TCPC_COMMAND,
				   TCPC_CMD_SRC_VBUS_DEFAULT);
		if (ret < 0)
			return ret;
	}

	if (sink) {
		ret = regmap_write(tcpci->regmap, TCPC_COMMAND,
				   TCPC_CMD_SINK_VBUS);
		if (ret < 0)
			return ret;
	}

	return 0;
}

/*
 * VENDOR DEVIATION #2: never transmit Hard Reset from a sink that runs on the
 * source's VBUS.
 *
 * The PD spec turns a sink Hard Reset into "source removes VBUS for
 * tSrcRecover (~660 ms) and brings it back".  A board powered through the same
 * cable loses power at that instant, drops to BL2 and boots again; if the
 * source is slow to restart its PD state machine after that, the next boot
 * again finds no Source_Capabilities within PD_T_SINK_WAIT_CAP and issues
 * another Hard Reset - an endless power cycle.
 *
 * Dropping the message costs nothing else: tcpm still walks
 * SNK_HARD_RESET_SINK_OFF -> SNK_HARD_RESET_SINK_ON and retries the whole
 * startup, so a mute source is retried instead of killing the board.  Report
 * TX success so the state machine is not stuck in PD_T_TCPC_TX_TIMEOUT.
 *
 * Set /sys/module/meson_typec_ctrl/parameters/skip_hard_reset to 0 to restore
 * the upstream behaviour (e.g. for PD compliance runs).
 */
static int tcpci_vendor_skip_hard_reset = 1;
module_param_named(skip_hard_reset, tcpci_vendor_skip_hard_reset, int, 0644);
MODULE_PARM_DESC(skip_hard_reset,
	"do not transmit Hard Reset from a sink powered by the source VBUS (default 1)");

/*
 * VENDOR DEVIATION #3: retry the PD session when the source stays mute.
 *
 * Suppressing the Hard Reset protects the board, but it also removes the only
 * thing that would make a silent source restart its PD transmitter.  A source
 * that boots slower than PD_T_SINK_WAIT_CAP (a Type-C monitor can take
 * seconds) therefore never answers: the three allowed Hard Resets are dropped,
 * hard_reset_state() drops to SNK_READY and tcpm stays there for good with no
 * contract, no Discover Identity, no pin assignment and no DP link - the board
 * keeps running with the panel dark.
 *
 * Measured on a Type-C monitor: good boot answers Get_Source_Cap 80 ms after
 * attach; the failing boot answered nothing during 3.9 s and ended in
 * SNK_READY, after which the whole display stack came up on the dummy mode.
 *
 * So walk the PD port through tcpm_tcpc_reset() until the source says
 * anything.  tcpm_tcpc_reset() re-runs tcpm_init(): PORT_RESET -> attach ->
 * SNK_WAIT_CAPABILITIES -> Get_Source_Cap, i.e. exactly the probe that a
 * freshly booted source answers.  It costs nothing when the source is mute and
 * stops by itself as soon as one PD message arrives.
 */
static int tcpci_vendor_pd_retry = 1;
module_param_named(pd_retry, tcpci_vendor_pd_retry, int, 0644);
MODULE_PARM_DESC(pd_retry,
	"restart the PD port while a VBUS powered sink gets no answer (default 1)");

static unsigned int tcpci_vendor_pd_retry_ms = 1200;
module_param_named(pd_retry_ms, tcpci_vendor_pd_retry_ms, uint, 0644);
MODULE_PARM_DESC(pd_retry_ms,
	"delay between two PD port restarts in ms (default 1200)");

static int tcpci_vendor_pd_retry_max = 12;
module_param_named(pd_retry_max, tcpci_vendor_pd_retry_max, int, 0644);
MODULE_PARM_DESC(pd_retry_max,
	"PD port restarts before giving up, ~15 s with the default delay (default 12)");

static void tcpci_pd_retry_work_fn(struct work_struct *work)
{
	struct tcpci *tcpci = container_of(work, struct tcpci, pd_retry_work.work);

	if (!tcpci_vendor_pd_retry || !tcpci->port)
		return;

	/*
	 * Any PD message means the source runs its transmitter again; from here
	 * on tcpm owns the state machine, so stop and refill the budget for the
	 * next time the source goes quiet.
	 */
	if (tcpci->pd_rx_seen) {
		tcpci->pd_retry_left = tcpci_vendor_pd_retry_max;
		return;
	}

	if (tcpci->pd_retry_left <= 0) {
		dev_err(tcpci->dev,
			"PD retry: source never answered, leaving the port alone\n");
		return;
	}
	tcpci->pd_retry_left--;
	dev_warn(tcpci->dev,
		 "PD retry: source silent, restarting PD port (%d left)\n",
		 tcpci->pd_retry_left);

	tcpm_tcpc_reset(tcpci->port);
	/* tcpm_init() suppressed the VBUS sample, restore the real level */
	meson_tcpci_resync_vbus(tcpci);

	/*
	 * After the first restart hard_reset_count has reached its limit, so
	 * tcpm drops straight to SNK_READY without asking for another Hard
	 * Reset - and without arming us from tcpci_pd_transmit().  Keep the
	 * probe going on our own until the source answers.
	 */
	tcpci->pd_rx_seen = false;
	schedule_delayed_work(&tcpci->pd_retry_work,
			      msecs_to_jiffies(tcpci_vendor_pd_retry_ms));
}

static void tcpci_arm_pd_retry(struct tcpci *tcpci)
{
	if (!tcpci_vendor_pd_retry || !tcpci->port)
		return;

	tcpci->pd_rx_seen = false;
	mod_delayed_work(system_wq, &tcpci->pd_retry_work,
			 msecs_to_jiffies(tcpci_vendor_pd_retry_ms));
}

static int tcpci_pd_transmit(struct tcpc_dev *tcpc, enum tcpm_transmit_type type,
			     const struct pd_message *msg, unsigned int negotiated_rev)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);
	u16 header = msg ? le16_to_cpu(msg->header) : 0;
	unsigned int reg, cnt;
	int ret;

	if (type == TCPC_TX_HARD_RESET && tcpci_vendor_skip_hard_reset) {
		dev_warn_ratelimited(tcpci->dev,
			"Hard Reset suppressed, sink is powered by VBUS, retry PD instead\n");
		/*
		 * Only the "no Source_Capabilities" recovery path deserves a
		 * port restart: a Hard Reset issued while a contract is live
		 * means normal operation, and restarting the port there would
		 * tear down a working display.  waiting_src_cap is set by the
		 * Get_Source_Cap transmission that precedes this state.
		 */
		if (tcpci->waiting_src_cap)
			tcpci_arm_pd_retry(tcpci);
		tcpm_pd_transmit_complete(tcpci->port, TCPC_TX_SUCCESS);
		return 0;
	}

	tcpci->waiting_src_cap = msg && pd_header_cnt(header) == 0 &&
				 pd_header_type(header) == PD_CTRL_GET_SOURCE_CAP;

	cnt = msg ? pd_header_cnt(header) * 4 : 0;
	/**
	 * TCPCI spec forbids direct access of TCPC_TX_DATA.
	 * But, since some of the chipsets offer this capability,
	 * it's fair to support both.
	 */
	if (tcpci->data->TX_BUF_BYTE_x_hidden) {
		u8 buf[TCPC_TRANSMIT_BUFFER_MAX_LEN] = {0,};
		u8 pos = 0;

		/* Payload + header + TCPC_TX_BYTE_CNT */
		buf[pos++] = cnt + 2;

		if (msg)
			memcpy(&buf[pos], &msg->header, sizeof(msg->header));

		pos += sizeof(header);

		if (cnt > 0)
			memcpy(&buf[pos], msg->payload, cnt);

		pos += cnt;
		ret = regmap_raw_write(tcpci->regmap, TCPC_TX_BYTE_CNT, buf, pos);
		if (ret < 0)
			return ret;
	} else {
		ret = regmap_write(tcpci->regmap, TCPC_TX_BYTE_CNT, cnt + 2);
		if (ret < 0)
			return ret;

		ret = tcpci_write16(tcpci, TCPC_TX_HDR, header);
		if (ret < 0)
			return ret;

		if (cnt > 0) {
			ret = regmap_raw_write(tcpci->regmap, TCPC_TX_DATA, &msg->payload, cnt);
			if (ret < 0)
				return ret;
		}
	}

	/* nRetryCount is 3 in PD2.0 spec where 2 in PD3.0 spec */
	reg = FIELD_PREP(TCPC_TRANSMIT_RETRY,
			 (negotiated_rev > PD_REV20
			  ? PD_RETRY_COUNT_3_0_OR_HIGHER
			  : PD_RETRY_COUNT_DEFAULT));
	reg |= FIELD_PREP(TCPC_TRANSMIT_TYPE, type);
	ret = regmap_write(tcpci->regmap, TCPC_TRANSMIT, reg);
	if (ret < 0)
		return ret;

	return 0;
}

static bool tcpci_cable_comm_capable(struct tcpc_dev *tcpc)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);

	return tcpci->data->cable_comm_capable;
}

static bool tcpci_attempt_vconn_swap_discovery(struct tcpc_dev *tcpc)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);

	if (tcpci->data->attempt_vconn_swap_discovery)
		return tcpci->data->attempt_vconn_swap_discovery(tcpci, tcpci->data);

	return false;
}

static int tcpci_init(struct tcpc_dev *tcpc)
{
	struct tcpci *tcpci = tcpc_to_tcpci(tcpc);
	unsigned long timeout = jiffies + msecs_to_jiffies(2000); /* XXX */
	unsigned int reg;
	int ret;

	/*
	 * VENDOR DEVIATION: arm the single VBUS sample that tcpm_init() takes
	 * right after this callback returns.  See tcpci_get_vbus().
	 */
	tcpci->probe_vbus_absent = true;

	while (time_before_eq(jiffies, timeout)) {
		ret = regmap_read(tcpci->regmap, TCPC_POWER_STATUS, &reg);
		if (ret < 0)
			return ret;
		if (!(reg & TCPC_POWER_STATUS_UNINIT))
			break;
		usleep_range(10000, 20000);
	}
	if (time_after(jiffies, timeout))
		return -ETIMEDOUT;

	ret = tcpci_write16(tcpci, TCPC_FAULT_STATUS, TCPC_FAULT_STATUS_ALL_REG_RST_TO_DEFAULT);
	if (ret < 0)
		return ret;

	/* Handle vendor init */
	if (tcpci->data->init) {
		ret = tcpci->data->init(tcpci, tcpci->data);
		if (ret < 0)
			return ret;
	}

	/* Clear all events */
	ret = tcpci_write16(tcpci, TCPC_ALERT, 0xffff);
	if (ret < 0)
		return ret;

	if (tcpci->controls_vbus)
		reg = TCPC_POWER_STATUS_VBUS_PRES;
	else
		reg = 0;
	ret = regmap_write(tcpci->regmap, TCPC_POWER_STATUS_MASK, reg);
	if (ret < 0)
		return ret;

	/* Enable Vbus detection */
	ret = regmap_write(tcpci->regmap, TCPC_COMMAND,
			   TCPC_CMD_ENABLE_VBUS_DETECT);
	if (ret < 0)
		return ret;

	reg = TCPC_ALERT_TX_SUCCESS | TCPC_ALERT_TX_FAILED |
		TCPC_ALERT_TX_DISCARDED | TCPC_ALERT_RX_STATUS |
		TCPC_ALERT_RX_HARD_RST | TCPC_ALERT_CC_STATUS;
	if (tcpci->controls_vbus)
		reg |= TCPC_ALERT_POWER_STATUS;
	/* Enable VSAFE0V status interrupt when detecting VSAFE0V is supported */
	if (tcpci->data->vbus_vsafe0v) {
		reg |= TCPC_ALERT_EXTENDED_STATUS;
		ret = regmap_write(tcpci->regmap, TCPC_EXTENDED_STATUS_MASK,
				   TCPC_EXTENDED_STATUS_VSAFE0V);
		if (ret < 0)
			return ret;
	}

	tcpci->alert_mask = reg;

	return 0;
}

irqreturn_t meson_tcpci_irq(struct tcpci *tcpci)
{
	u16 status;
	int ret;
	int irq_ret;
	unsigned int raw;

	tcpci_read16(tcpci, TCPC_ALERT, &status);
	irq_ret = status & tcpci->alert_mask;

process_status:
	/*
	 * Clear alert status for everything except RX_STATUS, which shouldn't
	 * be cleared until we have successfully retrieved message.
	 */
	if (status & ~TCPC_ALERT_RX_STATUS)
		tcpci_write16(tcpci, TCPC_ALERT,
			      status & ~TCPC_ALERT_RX_STATUS);

	if (status & TCPC_ALERT_CC_STATUS)
		tcpm_cc_change(tcpci->port);

	if (status & TCPC_ALERT_POWER_STATUS) {
		regmap_read(tcpci->regmap, TCPC_POWER_STATUS_MASK, &raw);
		/*
		 * If power status mask has been reset, then the TCPC
		 * has reset.
		 */
		if (raw == 0xff) {
			tcpm_tcpc_reset(tcpci->port);
			/* tcpm_init() suppressed the VBUS sample, restore it. */
			meson_tcpci_resync_vbus(tcpci);
		} else {
			tcpm_vbus_change(tcpci->port);
		}
	}

	if (status & TCPC_ALERT_RX_STATUS) {
		struct pd_message msg;
		unsigned int cnt, payload_cnt;
		u16 header;

		/* the source is talking again, see tcpci_pd_retry_work_fn() */
		tcpci->pd_rx_seen = true;

		regmap_read(tcpci->regmap, TCPC_RX_BYTE_CNT, &cnt);
		/*
		 * 'cnt' corresponds to READABLE_BYTE_COUNT in section 4.4.14
		 * of the TCPCI spec [Rev 2.0 Ver 1.0 October 2017] and is
		 * defined in table 4-36 as one greater than the number of
		 * bytes received. And that number includes the header. So:
		 */
		if (cnt > 3)
			payload_cnt = cnt - (1 + sizeof(msg.header));
		else
			payload_cnt = 0;

		tcpci_read16(tcpci, TCPC_RX_HDR, &header);
		msg.header = cpu_to_le16(header);

		if (WARN_ON(payload_cnt > sizeof(msg.payload)))
			payload_cnt = sizeof(msg.payload);

		if (payload_cnt > 0)
			regmap_raw_read(tcpci->regmap, TCPC_RX_DATA,
					&msg.payload, payload_cnt);

		/* Read complete, clear RX status alert bit */
		tcpci_write16(tcpci, TCPC_ALERT, TCPC_ALERT_RX_STATUS);

		tcpm_pd_receive(tcpci->port, &msg, TCPC_TX_SOP);
	}

	if (tcpci->data->vbus_vsafe0v && (status & TCPC_ALERT_EXTENDED_STATUS)) {
		ret = regmap_read(tcpci->regmap, TCPC_EXTENDED_STATUS, &raw);
		if (!ret && (raw & TCPC_EXTENDED_STATUS_VSAFE0V))
			tcpm_vbus_change(tcpci->port);
	}

	if (status & TCPC_ALERT_RX_HARD_RST)
		tcpm_pd_hard_reset(tcpci->port);

	if (status & TCPC_ALERT_TX_SUCCESS)
		tcpm_pd_transmit_complete(tcpci->port, TCPC_TX_SUCCESS);
	else if (status & TCPC_ALERT_TX_DISCARDED)
		tcpm_pd_transmit_complete(tcpci->port, TCPC_TX_DISCARDED);
	else if (status & TCPC_ALERT_TX_FAILED)
		tcpm_pd_transmit_complete(tcpci->port, TCPC_TX_FAILED);

	tcpci_read16(tcpci, TCPC_ALERT, &status);

	if (status & tcpci->alert_mask)
		goto process_status;

	return IRQ_RETVAL(irq_ret);
}

static int tcpci_parse_config(struct tcpci *tcpci)
{
	tcpci->controls_vbus = true; /* XXX */

	tcpci->tcpc.fwnode = device_get_named_child_node(tcpci->dev,
							 "connector");
	if (!tcpci->tcpc.fwnode) {
		dev_err(tcpci->dev, "Can't find connector node.\n");
		return -EINVAL;
	}

	return 0;
}

struct tcpci *meson_tcpci_register_port(struct device *dev,
					struct tcpci_data *data)
{
	struct tcpci *tcpci;
	int err;

	tcpci = devm_kzalloc(dev, sizeof(*tcpci), GFP_KERNEL);
	if (!tcpci)
		return ERR_PTR(-ENOMEM);

	tcpci->dev = dev;
	tcpci->data = data;
	tcpci->regmap = data->regmap;
	tcpci->pd_retry_left = tcpci_vendor_pd_retry_max;
	INIT_DELAYED_WORK(&tcpci->pd_retry_work, tcpci_pd_retry_work_fn);

	tcpci->tcpc.init = tcpci_init;
	tcpci->tcpc.get_vbus = tcpci_get_vbus;
	tcpci->tcpc.set_vbus = tcpci_set_vbus;
	tcpci->tcpc.set_cc = tcpci_set_cc;
	tcpci->tcpc.apply_rc = tcpci_apply_rc;
	tcpci->tcpc.get_cc = tcpci_get_cc;
	tcpci->tcpc.set_polarity = tcpci_set_polarity;
	tcpci->tcpc.set_vconn = tcpci_set_vconn;
	tcpci->tcpc.start_toggling = tcpci_start_toggling;

	tcpci->tcpc.set_pd_rx = tcpci_set_pd_rx;
	tcpci->tcpc.set_roles = tcpci_set_roles;
	tcpci->tcpc.pd_transmit = tcpci_pd_transmit;
	tcpci->tcpc.set_bist_data = tcpci_set_bist_data;
	tcpci->tcpc.enable_frs = tcpci_enable_frs;
	tcpci->tcpc.frs_sourcing_vbus = tcpci_frs_sourcing_vbus;
	tcpci->tcpc.set_partner_usb_comm_capable = tcpci_set_partner_usb_comm_capable;
	tcpci->tcpc.cable_comm_capable = tcpci_cable_comm_capable;
	tcpci->tcpc.attempt_vconn_swap_discovery = tcpci_attempt_vconn_swap_discovery;

	if (tcpci->data->check_contaminant)
		tcpci->tcpc.check_contaminant = tcpci_check_contaminant;

	if (tcpci->data->auto_discharge_disconnect) {
		tcpci->tcpc.enable_auto_vbus_discharge = tcpci_enable_auto_vbus_discharge;
		tcpci->tcpc.set_auto_vbus_discharge_threshold =
			tcpci_set_auto_vbus_discharge_threshold;
		regmap_update_bits(tcpci->regmap, TCPC_POWER_CTRL, TCPC_POWER_CTRL_BLEED_DISCHARGE,
				   TCPC_POWER_CTRL_BLEED_DISCHARGE);
	}

	if (tcpci->data->vbus_vsafe0v)
		tcpci->tcpc.is_vbus_vsafe0v = tcpci_is_vbus_vsafe0v;

	if (tcpci->data->set_orientation)
		tcpci->tcpc.set_orientation = tcpci_set_orientation;

	err = tcpci_parse_config(tcpci);
	if (err < 0)
		return ERR_PTR(err);

	tcpci->port = tcpm_register_port(tcpci->dev, &tcpci->tcpc);
	if (IS_ERR(tcpci->port)) {
		fwnode_handle_put(tcpci->tcpc.fwnode);
		return ERR_CAST(tcpci->port);
	}

	/*
	 * tcpm_register_port() has already run tcpm_init(), so the VBUS sample
	 * was taken with vbus_never_low deliberately left clear.  Restore the
	 * real level now that port->lock is not held anymore.
	 */
	dev_info(dev, "tcpm: VBUS present at init = %d, never-low guard applied\n",
		 tcpci_read_vbus(tcpci));
	meson_tcpci_resync_vbus(tcpci);

	return tcpci;
}

void meson_tcpci_unregister_port(struct tcpci *tcpci)
{
	cancel_delayed_work_sync(&tcpci->pd_retry_work);
	tcpm_unregister_port(tcpci->port);
	fwnode_handle_put(tcpci->tcpc.fwnode);
}
