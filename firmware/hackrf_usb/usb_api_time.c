/*
 * Copyright 2025 Fabrizio Pollastri <mxgbot@gmail.com>
 *
 * This file is part of HackRF.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2, or (at your option)
 * any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; see the file COPYING.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street,
 * Boston, MA 02110-1301, USA.
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <math.h>

#include <clock_gen.h>
#include <cpu_clock.h>
#include <platform_detect.h>
#include <si5351c.h>
#include <libopencm3/lpc43xx/creg.h>
#include <libopencm3/lpc43xx/cgu.h>
#include <libopencm3/lpc43xx/m4/nvic.h>
#include <libopencm3/lpc43xx/timer.h>

#ifdef IS_HACKRF_ONE
	#include <libopencm3/lpc43xx/scu.h>
	#include <platform_scu.h>
	#include <portapack.h>
#endif

#include <usb_queue.h>

#include "usb_api_time.h"

#define PPS1_CLK_INIT_DIVISOR (204000000 - 1)
#define PPS1_WIDTH (4000) /* 20 us 1pps pulse width @200 MHz cpu clock. */
#define TRIG_INIT_DELAY (40000000) /* 200 ms trigger delay @200 MHz cpu clock. */
#define TRIG_DELAY_DISABLE (0xFFFFFFFF)
#define TRIG_HOLD_INVALID (0xFF)
#define HTIME_MS_DENOMINATOR ((1u << 20) - 1)

int64_t seconds;
int64_t new_seconds;
uint32_t new_divisor;
uint32_t one_pps_divisor;
uint32_t current_divisor;
uint32_t new_trig_delay;
uint32_t current_trig_delay;
uint8_t new_trig_hold_enable;
uint8_t current_trig_hold_enable;
uint8_t pps_out_enable;
uint32_t pps_in_phase;
uint32_t pps_period_count;
uint32_t last_pps_in_period;
uint8_t pps_in_active;

static void htime_set_multisynth(
	si5351c_driver_t* const drv,
	uint8_t msn,
	uint32_t divisor_numerator,
	uint8_t rdiv)
{
	const uint32_t c = HTIME_MS_DENOMINATOR;
	const uint32_t whole = divisor_numerator / c;
	const uint32_t fraction = 128 * (divisor_numerator % c);
	const uint32_t p1 = 128 * whole + fraction / c - 512;
	const uint32_t p2 = fraction % c;

	if (drv->clk[msn].mode != SI5351C_MODE_FRAC) {
		si5351c_set_int_mode(drv, msn, 0);
	}
	si5351c_configure_multisynth(drv, msn, p1, p2, c, rdiv);
}

void time_timer_init(void)
{
	/* no prescaler */
	timer_set_prescaler(TIMER3, 0);

	/* count cpu clock cycles */
	timer_set_mode(TIMER3, TIMER_CTCR_MODE_TIMER);

	/* reset counter and do pps interrupt when match register 0 (R0) */
	TIMER3_MCR = TIMER_MCR_MR0R | TIMER_MCR_MR0I | TIMER_MCR_MR1I;
	/* PPS input capture on CAP0 rising edge with interrupt. */
	TIMER3_CCR = TIMER_CCR_CAP0RE | TIMER_CCR_CAP0I;

	/* 1pps leading edge: at next R0 match, set to 1 the external output. */
	pps_out_enable = 1;
	TIMER3_EMR = (TIMER_EMR_EMC_SET << TIMER_EMR_EMC0_SHIFT);

	/* set proper divisor (1Hz) to match R0 */
	TIMER3_MR0 = PPS1_CLK_INIT_DIVISOR;
	current_divisor = PPS1_CLK_INIT_DIVISOR;

	/* sampling trigger leading edge: at next R1 match, set to 1 the
	 * external output. */
	TIMER3_EMR |= (TIMER_EMR_EMC_SET << TIMER_EMR_EMC1_SHIFT);

	/* set init trigger delay to match R1 */
	TIMER3_MR1 = TRIG_DELAY_DISABLE;
	current_trig_delay = TRIG_DELAY_DISABLE;

	/* prevent TIMER3_MR3 from interfering with SCT */
	CREG_CREG6 |= CREG_CREG6_CTOUTCTRL;

	/* clear second counter and pending new values */
	seconds = 0;
	new_divisor = 0;
	one_pps_divisor = 0;
	new_seconds = 0;
	new_trig_delay = 0;
	new_trig_hold_enable = TRIG_HOLD_INVALID;
	current_trig_hold_enable = 0;
	pps_period_count = 0;
	last_pps_in_period = 0;
	pps_in_active = 0;

	/* enable 1pps interrupt */
	nvic_enable_irq(NVIC_TIMER3_IRQ);

	/* start counting */
	timer_reset(TIMER3);
	timer_enable_counter(TIMER3);

#ifdef IS_HACKRF_ONE
	/* PortaPack detection has run before time_timer_init(). */
	if (IS_HACKRF_ONE && !portapack_present()) {
		const platform_scu_t* scu = platform_scu();
		const uint16_t timer_pin_config = SCU_GPIO_PDN | SCU_CONF_FUNCTION6;

		scu_pinmux(scu->PINMUX_PP_IO_STBX, timer_pin_config); /* P2_0: PPS in, CAP0 */
		scu_pinmux(scu->PINMUX_PP_LCD_TE, timer_pin_config); /* P2_3: PPS out, MAT0 */
		scu_pinmux(scu->PINMUX_PP_LCD_RDX, timer_pin_config); /* P2_4: trigger out, MAT1 */
	}
#endif
}

void timer3_isr(void)
{
	/* Process trigger state machine on MR1 interrupt. */
	if (TIMER3_IR & TIMER_IR_MR1INT) {
		uint32_t emc1_mode = (TIMER3_EMR >> TIMER_EMR_EMC1_SHIFT) & 0x3;

		/* Only act after a leading-edge match (EMC1 was SET). */
		if (emc1_mode == TIMER_EMR_EMC_SET) {
			/* No interrupt at trailing edge, managed by PPS interrupt. */
			TIMER3_MCR &= ~TIMER_MCR_MR1I;

			if (!current_trig_hold_enable) {
				/* Trigger trailing edge at PPS leading edge. */
				TIMER3_MR1 = TIMER3_MR0;
				TIMER3_EMR &= ~(0x3 << TIMER_EMR_EMC1_SHIFT);
				TIMER3_EMR |= (TIMER_EMR_EMC_CLEAR << TIMER_EMR_EMC1_SHIFT);
			} else {
				/* Hold active: suppress trailing edge action. */
				TIMER3_EMR &= ~(0x3 << TIMER_EMR_EMC1_SHIFT);
				TIMER3_EMR |= (TIMER_EMR_EMC_NOTHING << TIMER_EMR_EMC1_SHIFT);
			}
		}

		/* Clear pending match-1 interrupt. */
		TIMER3_IR |= TIMER_IR_MR1INT;
	}

	/* Process input PPS phase measure only on CAP0 interrupt. */
	if (TIMER3_IR & TIMER_IR_CR0INT) {
		pps_in_phase = TIMER3_CR0;

		/*
		 * Small phases can be too short for ISR turnaround; shift by one full
		 * current period so the one-shot divisor remains valid.
		 */
		if (pps_in_phase < (2 * PPS1_WIDTH)) {
			pps_in_phase += current_divisor;
		}

		/* Align next PPS period with captured external PPS phase. */
		one_pps_divisor = pps_in_phase;
		last_pps_in_period = pps_period_count;
		pps_in_active = 1;

		/* clear pending capture-0 interrupt */
		TIMER3_IR |= TIMER_IR_CR0INT;
	}

	/* Process PPS state machine only on MR0 interrupt. */
	if (TIMER3_IR & TIMER_IR_MR0INT) {
		/* if start of PPS pulse: PPS is set (leading edge) and match
		 * R0 is set to count until to next PPS trailing edge. */
		if (TIMER3_MR0 != PPS1_WIDTH) {
			pps_period_count++;

			if (pps_in_active && ((pps_period_count - last_pps_in_period) > 2)) {
				pps_in_active = 0;
			}

			/* second counter */
			seconds++;

			/* if requested, set new current divisor. */
			if (new_divisor) {
				current_divisor = new_divisor;
				new_divisor = 0;
			}

			/* if requested, update seconds in sync with the new second. */
			if (new_seconds) {
				seconds = new_seconds;
				new_seconds = 0;
			}

			/* if requested, update new trig delay. */
			if (new_trig_delay) {
				current_trig_delay = new_trig_delay;
				new_trig_delay = 0;
			}

			/* sample trigger hold at PPS boundary. */
			if (new_trig_hold_enable != TRIG_HOLD_INVALID) {
				current_trig_hold_enable = new_trig_hold_enable;
				new_trig_hold_enable = TRIG_HOLD_INVALID;
			}

			/* Prepare trigger leading edge if enabled and hold is off. */
			if ((current_trig_delay != TRIG_DELAY_DISABLE) &&
			    !current_trig_hold_enable) {
				TIMER3_MR1 = current_trig_delay;
				TIMER3_EMR &= ~(0x3 << TIMER_EMR_EMC1_SHIFT);
				TIMER3_EMR |= (TIMER_EMR_EMC_SET << TIMER_EMR_EMC1_SHIFT);
				TIMER3_MCR |= TIMER_MCR_MR1I;
			}

			/* set R0 match value to keep PPS high for the given time */
			TIMER3_MR0 = PPS1_WIDTH;
			TIMER3_EMR &= ~(0x3 << TIMER_EMR_EMC0_SHIFT);
			TIMER3_EMR |= (TIMER_EMR_EMC_CLEAR << TIMER_EMR_EMC0_SHIFT);
			TIMER3_MCR &= ~TIMER_MCR_MR0R;
		} else {
			/* End of PPS pulse. */
			if (one_pps_divisor) {
				TIMER3_MR0 = one_pps_divisor;
				one_pps_divisor = 0;
			} else {
				TIMER3_MR0 = current_divisor;
			}

			TIMER3_EMR &= ~(0x3 << TIMER_EMR_EMC0_SHIFT);
			if (pps_out_enable) {
				TIMER3_EMR |= (TIMER_EMR_EMC_SET << TIMER_EMR_EMC0_SHIFT);
			} else {
				TIMER3_EMR |= (TIMER_EMR_EMC_CLEAR << TIMER_EMR_EMC0_SHIFT);
			}

			TIMER3_MCR |= TIMER_MCR_MR0R;
		}

		/* clear pending interrupt */
		TIMER3_IR |= TIMER_IR_MR0INT;
	}
}

usb_request_status_t usb_vendor_request_time_set_divisor_next_pps(
	usb_endpoint_t* const endpoint,
	const usb_transfer_stage_t stage)
{
	static uint32_t divisor = 0;

	if (stage == USB_TRANSFER_STAGE_SETUP) {
		usb_transfer_schedule_block(
			endpoint->out,
			(uint8_t*) &divisor,
			sizeof(divisor),
			NULL,
			NULL);
		return USB_REQUEST_STATUS_OK;
	}

	if (stage == USB_TRANSFER_STAGE_DATA) {
		new_divisor = divisor;
		usb_transfer_schedule_ack(endpoint->in);
	}

	return USB_REQUEST_STATUS_OK;
}

usb_request_status_t usb_vendor_request_time_set_divisor_one_pps(
	usb_endpoint_t* const endpoint,
	const usb_transfer_stage_t stage)
{
	static uint32_t divisor = 0;

	if (stage == USB_TRANSFER_STAGE_SETUP) {
		usb_transfer_schedule_block(
			endpoint->out,
			(uint8_t*) &divisor,
			sizeof(divisor),
			NULL,
			NULL);
		return USB_REQUEST_STATUS_OK;
	}

	if (stage == USB_TRANSFER_STAGE_DATA) {
		one_pps_divisor = divisor;
		usb_transfer_schedule_ack(endpoint->in);
	}

	return USB_REQUEST_STATUS_OK;
}

usb_request_status_t usb_vendor_request_time_set_trig_delay_next_pps(
	usb_endpoint_t* const endpoint,
	const usb_transfer_stage_t stage)
{
	static uint32_t trig_delay = 0;

	if (stage == USB_TRANSFER_STAGE_SETUP) {
		usb_transfer_schedule_block(
			endpoint->out,
			(uint8_t*) &trig_delay,
			sizeof(trig_delay),
			NULL,
			NULL);
		return USB_REQUEST_STATUS_OK;
	}

	if (stage == USB_TRANSFER_STAGE_DATA) {
		new_trig_delay = trig_delay;
		usb_transfer_schedule_ack(endpoint->in);
	}

	return USB_REQUEST_STATUS_OK;
}

usb_request_status_t usb_vendor_request_time_get_seconds_now(
	usb_endpoint_t* const endpoint,
	const usb_transfer_stage_t stage)
{
	int64_t secs;

	if (stage == USB_TRANSFER_STAGE_SETUP) {
		secs = seconds;
		usb_transfer_schedule_block(
			endpoint->in,
			(uint8_t*) &secs,
			sizeof(secs),
			NULL,
			NULL);
		usb_transfer_schedule_ack(endpoint->out);
	}

	return USB_REQUEST_STATUS_OK;
}

usb_request_status_t usb_vendor_request_time_set_seconds_now(
	usb_endpoint_t* const endpoint,
	const usb_transfer_stage_t stage)
{
	static int64_t secs = 0;

	if (stage == USB_TRANSFER_STAGE_SETUP) {
		usb_transfer_schedule_block(
			endpoint->out,
			(uint8_t*) &secs,
			sizeof(secs),
			NULL,
			NULL);
		return USB_REQUEST_STATUS_OK;
	}

	if (stage == USB_TRANSFER_STAGE_DATA) {
		seconds = secs;
		usb_transfer_schedule_ack(endpoint->in);
	}

	return USB_REQUEST_STATUS_OK;
}

usb_request_status_t usb_vendor_request_time_set_seconds_next_pps(
	usb_endpoint_t* const endpoint,
	const usb_transfer_stage_t stage)
{
	static int64_t secs = 0;

	if (stage == USB_TRANSFER_STAGE_SETUP) {
		usb_transfer_schedule_block(
			endpoint->out,
			(uint8_t*) &secs,
			sizeof(secs),
			NULL,
			NULL);
		return USB_REQUEST_STATUS_OK;
	}

	if (stage == USB_TRANSFER_STAGE_DATA) {
		new_seconds = secs;
		usb_transfer_schedule_ack(endpoint->in);
	}

	return USB_REQUEST_STATUS_OK;
}

usb_request_status_t usb_vendor_request_time_get_ticks_now(
	usb_endpoint_t* const endpoint,
	const usb_transfer_stage_t stage)
{
	if (stage == USB_TRANSFER_STAGE_SETUP) {
		uint32_t ticks = timer_get_counter(TIMER3);
		usb_transfer_schedule_block(
			endpoint->in,
			(uint8_t*) &ticks,
			sizeof(ticks),
			NULL,
			NULL);
		usb_transfer_schedule_ack(endpoint->out);
	}

	return USB_REQUEST_STATUS_OK;
}

usb_request_status_t usb_vendor_request_time_set_ticks_now(
	usb_endpoint_t* const endpoint,
	const usb_transfer_stage_t stage)
{
	static uint32_t ticks = 0;

	if (stage == USB_TRANSFER_STAGE_SETUP) {
		usb_transfer_schedule_block(
			endpoint->out,
			(uint8_t*) &ticks,
			sizeof(ticks),
			NULL,
			NULL);
		return USB_REQUEST_STATUS_OK;
	}

	if (stage == USB_TRANSFER_STAGE_DATA) {
		timer_disable_counter(TIMER3);
		timer_set_counter(TIMER3, ticks);
		timer_enable_counter(TIMER3);
		usb_transfer_schedule_ack(endpoint->in);
	}

	return USB_REQUEST_STATUS_OK;
}

usb_request_status_t usb_vendor_request_time_set_clk_freq(
	usb_endpoint_t* const endpoint,
	const usb_transfer_stage_t stage)
{
	static double freq = 0;
	static bool alternate = false;

	if (stage == USB_TRANSFER_STAGE_SETUP) {
		usb_transfer_schedule_block(
			endpoint->out,
			(uint8_t*) &freq,
			sizeof(freq),
			NULL,
			NULL);
		return USB_REQUEST_STATUS_OK;
	}

	if (stage == USB_TRANSFER_STAGE_DATA) {
		/* Round the 2x sample-clock divider once. On r9 the MCU uses
		 * twice that divider, so rounding cannot cause relative drift.
		 */
		uint32_t sample_divisor =
			(uint32_t) llround((400e6 / freq) * HTIME_MS_DENOMINATOR);
#ifdef IS_H1_R9
		if (IS_H1_R9) {
			if (alternate) {
				htime_set_multisynth(&si5351c, 1, sample_divisor, SI5351C_DIV_1);
				htime_set_multisynth(&si5351c, 2, 2 * sample_divisor, SI5351C_DIV_1);
			} else {
				htime_set_multisynth(&si5351c, 2, 2 * sample_divisor, SI5351C_DIV_1);
				htime_set_multisynth(&si5351c, 1, sample_divisor, SI5351C_DIV_1);
			}
			alternate = !alternate;
		}
#endif
#ifdef IS_NOT_H1_R9
		if (IS_NOT_H1_R9) {
			htime_set_multisynth(&si5351c, 0, sample_divisor, SI5351C_DIV_2);
		}
#endif
		usb_transfer_schedule_ack(endpoint->in);
	}

	return USB_REQUEST_STATUS_OK;
}

usb_request_status_t usb_vendor_request_time_set_mcu_clk_sync(
	usb_endpoint_t* const endpoint,
	const usb_transfer_stage_t stage)
{
	if (stage == USB_TRANSFER_STAGE_SETUP) {
#ifdef IS_HACKRF_ONE
		if (IS_HACKRF_ONE) {
			if (endpoint->setup.value) {
				activate_best_clock_source();
				si5351c_mcu_clk_sync(&si5351c, true);
				cpu_clock_init(CGU_SRC_GP_CLKIN, 20);
			} else {
				cpu_clock_init(CGU_SRC_XTAL, 17);
				si5351c_mcu_clk_sync(&si5351c, false);
			}
		}
#endif
		usb_transfer_schedule_ack(endpoint->in);
	}

	return USB_REQUEST_STATUS_OK;
}

usb_request_status_t usb_vendor_request_time_set_trig_hold_enable_next_pps(
	usb_endpoint_t* const endpoint,
	const usb_transfer_stage_t stage)
{
	if (stage == USB_TRANSFER_STAGE_SETUP) {
		new_trig_hold_enable = endpoint->setup.value > 0;
		usb_transfer_schedule_ack(endpoint->in);
	}

	return USB_REQUEST_STATUS_OK;
}

usb_request_status_t usb_vendor_request_time_set_pps_out_enable_next_pps(
	usb_endpoint_t* const endpoint,
	const usb_transfer_stage_t stage)
{
	if (stage == USB_TRANSFER_STAGE_SETUP) {
		pps_out_enable = endpoint->setup.value > 0;
		usb_transfer_schedule_ack(endpoint->in);
	}

	return USB_REQUEST_STATUS_OK;
}

usb_request_status_t usb_vendor_request_time_get_pps_in_active(
	usb_endpoint_t* const endpoint,
	const usb_transfer_stage_t stage)
{
	uint8_t active;

	if (stage == USB_TRANSFER_STAGE_SETUP) {
		active = pps_in_active;
		usb_transfer_schedule_block(
			endpoint->in,
			(uint8_t*) &active,
			sizeof(active),
			NULL,
			NULL);
		usb_transfer_schedule_ack(endpoint->out);
	}

	return USB_REQUEST_STATUS_OK;
}
