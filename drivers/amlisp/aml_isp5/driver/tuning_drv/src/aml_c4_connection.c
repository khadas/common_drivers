/*
 * Copyright (C) 2019-2024 Amlogic, Inc. All rights reserved.
 *
 * All information contained herein is Amlogic confidential.
 *
 * This software is provided to you pursuant to Software License Agreement
 * (SLA) with Amlogic Inc ("Amlogic"). This software may be used
 * only in accordance with the terms of this agreement.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification is strictly prohibited without prior written permission from
 * Amlogic.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#define ALIGNMENT_MASK 0
#include <linux/vmalloc.h>
#include <linux/kernel.h>

#include "aml_ctrl_channel.h"

#include "aml_chardev.h"

#include "aml_command_api.h"
#include "aml_c4_connection.h"
#include "aml_c4_lut.h"

#define AISP_CONNECTION_TRACE( ... )

#define HEADER_SIZE 12

enum {
    API_RESET = 0,
    API_READ,
    API_WRITE
};

enum TransactionType {
    TransactionTypeRegRead = 1,
    TransactionTypeRegWrite,
    TransactionTypeRegMaskWrite,
    TransactionTypeLUTRead,
    TransactionTypeLUTWrite,

    TransactionTypeAPIRead = 10,
    TransactionTypeAPIWrite,

    TransactionTypeBUFRead = 20,
    TransactionTypeBUFWrite
};

typedef int ( *data_read_f )( void *p_ctrl, uint8_t *data, int size );
typedef int ( *data_write_f )( void *p_ctrl, const uint8_t *data, int size );

enum {
    STATE_IDLE,
    STATE_RX_DATA,
    STATE_SKIP_DATA,
    STATE_TX_PACKET
};

typedef struct {
    void *param;
    data_read_f data_read;
    data_write_f data_write;
    int state;
    uint8_t *buffer;
    uint32_t rx_buffer_inx;
    uint32_t rx_buffer_size;
    uint32_t tx_buffer_inx;
    uint32_t tx_buffer_size;
} connection_t;

#define CONNECTION_BUFFER_SIZE (120*1024)

#define ISP_HAS_CONNECTION_CHARDEV 1
#define ISP_HAS_STREAM_CONNECTION  1

#if ISP_HAS_STREAM_CONNECTION
connection_t con;
uint32_t camera_id = 0;
void __iomem *p_hw_base = NULL;
struct isp_info_t dev_info[4];
int ctrl_queue_state = 0;

static void reset_connection( void )
{
    con.state = STATE_IDLE;
    con.rx_buffer_inx = 0;
    con.tx_buffer_inx = 0;
}

extern void *aisp_get_api_ctx_ptr( void );
#endif //ISP_HAS_STREAM_CONNECTION

void aisp_connection_init( void )
{
    if ( !aisp_chardev_init() ) {
        con.data_read = (data_read_f)aisp_chardev_read;
        con.data_write = (data_write_f)aisp_chardev_write;
        con.buffer = vmalloc(CONNECTION_BUFFER_SIZE);
    }
}

uint8_t application_command( int idx, uint8_t command_type, uint8_t command, uint32_t value, uint8_t direction, uint32_t *ret_value )
{
    uint8_t ret = SUCCESS;
    switch (idx) {
        case 0:
            ret = application_command0( command_type, command, value, direction, ret_value );
            break;
        default:
            ret = application_command0( command_type, command, value, direction, ret_value );
            break;
    }
    return ret;
}

uint8_t application_api_calibration( int idx, uint8_t type, uint8_t id, uint8_t direction, void *data, uint32_t data_size, uint32_t *ret_value )
{
    uint8_t ret = SUCCESS;
    switch (idx) {
        case 0:
            ret = application_api_calibration0( type, id, direction, data, data_size, ret_value );
            break;
        default:
            ret = application_api_calibration0( type, id, direction, data, data_size, ret_value );
            break;
    }

    return ret;
}

void aisp_connection_destroy( void )
{
#if ISP_HAS_STREAM_CONNECTION
#if ISP_HAS_CONNECTION_CHARDEV
    int rc = aisp_chardev_destroy();
    if ( rc )
        pr_err("Unable to destroy character device with error %d\n", rc);
#endif /* connection type */
    con.param = NULL;
    con.data_read = NULL;
    con.data_write = NULL;
    if (con.buffer)
        vfree(con.buffer);
#endif /* ISP_HAS_STREAM_CONNECTION */
}

uint32_t system_hw_read_32( u32 addr )
{
    uint32_t result = 0;
    if ( p_hw_base != NULL ) {
        result = readl(p_hw_base + addr);
    }

    return result;
}

void system_hw_write_32( u32 addr, uint32_t data )
{
    if ( p_hw_base != NULL ) {
        writel(data, p_hw_base + addr);
    }
}

#if ISP_HAS_STREAM_CONNECTION
static void write_32( uint32_t addr, uint8_t value, uint8_t msk )
{
    int shift = ( addr & 3 ) << 3;
    uint32_t mask = msk << shift;
    uint32_t addr_align = addr & ~3;
    uint32_t rc = 0;
    // Use SW registers for ping/pong memory, otherwise, use HW registers.
    if ( addr < ISP_CONFIG_LUT_OFFSET ) {
        uint32_t data = system_hw_read_32( addr_align );
        data = ( data & ~mask ) | ( ( uint32_t )( value & msk ) << shift );
        system_hw_write_32( addr_align, data );
    } else {
        // read from software context
        uintptr_t sw_addr = addr_align;
        uint32_t data = 0;
        application_command( camera_id, TREGISTERS, REGISTERS_SOURCE_ID, ISP, COMMAND_SET, &rc );
        application_command( camera_id, TREGISTERS, REGISTERS_SIZE_ID, 32, COMMAND_SET, &rc );
        application_command( camera_id, TREGISTERS, REGISTERS_ADDRESS_ID, sw_addr, COMMAND_SET, &rc );
        application_command( camera_id, TREGISTERS, REGISTERS_VALUE_ID, 0, COMMAND_GET, &data );
        data = ( data & ~mask ) | ( ( uint32_t )( value & msk ) << shift );
        application_command( camera_id, TREGISTERS, REGISTERS_VALUE_ID, data, COMMAND_SET, &rc );
    }
}

static uint32_t read_32( uint32_t addr )
{
    uint32_t addr_align = addr & ~3;
    uint32_t data = 0;

    // Use SW registers for ping/pong memory, otherwise, use HW registers.
    if ( addr < ISP_CONFIG_LUT_OFFSET ) {
        data = system_hw_read_32( addr_align );
    } else {
        uintptr_t sw_addr = addr_align;
        data = system_hw_read_32( sw_addr );
    }

    return data;
}

static void process_request( void )
{
    uint32_t *rx_buf = (uint32_t *)&con.buffer[8];
    uint32_t *tx_buf = (uint32_t *)con.buffer;
    uint16_t type = ( *rx_buf++ ) & 0xFFFF;
    switch ( type ) {
    case TransactionTypeRegRead:
        if ( con.rx_buffer_size == HEADER_SIZE + 8 ) {
            uint32_t addr = *rx_buf++;
            uint32_t size = *rx_buf++;
            uint32_t value;
            uint32_t tmp_size = size / 4;
            if ( size <= CONNECTION_BUFFER_SIZE - HEADER_SIZE - 4 ) {
                uint8_t *b = &con.buffer[HEADER_SIZE + 4];
                con.tx_buffer_size = HEADER_SIZE + 4 + size;
                tx_buf[3] = SUCCESS;

                if (addr >= 0x80000) {
                    p_hw_base = dev_info[camera_id].disp_base;
                    addr -= 0x80000;
                } else if (addr >= 0x18000) {
                    p_hw_base = dev_info[camera_id].mipi_base;
                    addr -= 0x18000;
                } else {
                    p_hw_base = dev_info[camera_id].isp_base;
                }

                if (addr == 0x40000) {
                    *b = camera_id;
                    pr_info("camera id to user setting : %d\n", camera_id);
                } else {
                    while ( tmp_size-- ) {
                        value = read_32(addr); //system_sw_read_8(addr++);
                        *b++ = (value >> 0) & 0xff;
                        *b++ = (value >> 8) & 0xff;
                        *b++ = (value >> 16) & 0xff;
                        *b++ = (value >> 24) & 0xff;
                        addr += 4;
                    }
                }
            } else {
                con.tx_buffer_size = HEADER_SIZE + 4;
                tx_buf[3] = FAIL;
            }
        } else {
            con.tx_buffer_size = HEADER_SIZE;
        }
        break;
    case TransactionTypeRegWrite:
        if ( con.rx_buffer_size >= HEADER_SIZE + 8 ) {
            uint32_t addr = *rx_buf++;
            uint32_t size = *rx_buf++;
            con.tx_buffer_size = HEADER_SIZE + 4;
            if ( size <= con.rx_buffer_size - HEADER_SIZE - 8 ) {
                uint8_t *b = &con.buffer[HEADER_SIZE + 8];
                tx_buf[3] = SUCCESS;

               if (addr >= 0x80000) {
                    p_hw_base = dev_info[camera_id].disp_base;
                    addr -= 0x80000;
                } else if (addr >= 0x18000) {
                    p_hw_base = dev_info[camera_id].mipi_base;
                    addr -= 0x18000;
                } else {
                   p_hw_base = dev_info[camera_id].isp_base;
                }

                if (addr == 0x40000) {
                    camera_id = *b;
                    if (dev_info[camera_id].isp_base)
                        p_hw_base = dev_info[camera_id].isp_base;
                    else
                        p_hw_base = NULL;
                } else {
                    while ( size-- ) {
                        write_32( addr++, *b++, 0xFF );
                    }
                }
            } else {
                tx_buf[3] = FAIL;
            }

        } else {
            con.tx_buffer_size = HEADER_SIZE;
        }
        break;
    case TransactionTypeRegMaskWrite:
        if ( con.rx_buffer_size >= HEADER_SIZE + 8 ) {
            uint32_t addr = *rx_buf++;
            uint32_t size = *rx_buf++;
            con.tx_buffer_size = HEADER_SIZE + 4;
            if ( 2 * size <= con.rx_buffer_size - HEADER_SIZE - 8 ) {
                uint8_t *b = &con.buffer[HEADER_SIZE + 8];
                uint8_t *m = &con.buffer[HEADER_SIZE + 8 + size];
                tx_buf[3] = SUCCESS;

                if (addr >= 0x80000) {
                    p_hw_base = dev_info[camera_id].disp_base;
                    addr -= 0x80000;
                } else if (addr >= 0x18000) {
                    p_hw_base = dev_info[camera_id].mipi_base;
                    addr -= 0x18000;
                } else {
                    p_hw_base = dev_info[camera_id].isp_base;
                }

                if (addr == 0x40000) {
                    camera_id = *b;
                    if (dev_info[camera_id].isp_base)
                        p_hw_base = dev_info[camera_id].isp_base;
                    else
                        p_hw_base = NULL;
                } else {
                    while ( size-- ) {
                        uint8_t mask = *m++;
                        uint8_t val = *b++;
                        write_32( addr, val, mask );
                        addr++;
                    }
                }
            } else {
                tx_buf[3] = FAIL;
            }
        } else {
            con.tx_buffer_size = HEADER_SIZE;
        }
        break;
    case TransactionTypeLUTRead:
        if ( con.rx_buffer_size == HEADER_SIZE + 8 ) {
            uint32_t addr = *rx_buf++;
            uint32_t size = *rx_buf++;
            if ( size <= CONNECTION_BUFFER_SIZE - HEADER_SIZE - 4 && !( addr & 3 ) ) {
                uint32_t *b = &tx_buf[4];
                con.tx_buffer_size = HEADER_SIZE + 4 + size;
                tx_buf[3] = SUCCESS;
                aisp_read_lut(addr, b, size / 4);
            } else {
                con.tx_buffer_size = HEADER_SIZE + 4;
                tx_buf[3] = FAIL;
            }
        } else {
            con.tx_buffer_size = HEADER_SIZE;
        }
        break;
    case TransactionTypeLUTWrite:
        if ( con.rx_buffer_size >= HEADER_SIZE + 8 ) {
            uint32_t addr = *rx_buf++;
            uint32_t size = *rx_buf++;
            con.tx_buffer_size = HEADER_SIZE + 4;
            if ( size <= con.rx_buffer_size - HEADER_SIZE - 8 && !( addr & 3 ) ) {
                tx_buf[3] = SUCCESS;
                aisp_write_lut(addr, rx_buf, size / 4);
            } else {
                tx_buf[3] = FAIL;
            }
        } else {
            con.tx_buffer_size = HEADER_SIZE;
        }
        break;
    case TransactionTypeAPIRead:
        if ( con.rx_buffer_size == HEADER_SIZE + 8 ) {
            uint8_t t = rx_buf[0] & 0xFF;
            uint8_t c = ( rx_buf[0] >> 8 ) & 0xFF;
            con.tx_buffer_size = HEADER_SIZE + 8;
            tx_buf[3] = application_command( camera_id, t, c, rx_buf[1], COMMAND_GET, &tx_buf[4] );
        } else {
            con.tx_buffer_size = HEADER_SIZE;
        }
        break;
    case TransactionTypeAPIWrite:
        if ( con.rx_buffer_size == HEADER_SIZE + 8 ) {
            uint8_t t = rx_buf[0] & 0xFF;
            uint8_t c = ( rx_buf[0] >> 8 ) & 0xFF;
            con.tx_buffer_size = HEADER_SIZE + 8;
            tx_buf[3] = application_command( camera_id, t, c, rx_buf[1], COMMAND_SET, &tx_buf[4] );
        } else {
            con.tx_buffer_size = HEADER_SIZE;
        }
        break;
    case TransactionTypeBUFRead:
        if ( con.rx_buffer_size == HEADER_SIZE + 8 ) {
            uint8_t id = rx_buf[0] & 0xFF;
            uint8_t buf_class = ( rx_buf[0] >> 8 ) & 0xFF;
            uint32_t size = rx_buf[1];
            uint32_t value;
            if ( size <= CONNECTION_BUFFER_SIZE - HEADER_SIZE - 4 ) {
                switch ( buf_class ) {
                case STATIC_CALIBRATIONS_ID:
                case DYNAMIC_CALIBRATIONS_ID:
                    con.tx_buffer_size = HEADER_SIZE + 4 + size;
                    tx_buf[3] = application_api_calibration( camera_id, buf_class, id, COMMAND_GET, &tx_buf[4], size, &value );
                    if ( tx_buf[3] != SUCCESS ) {
                        con.tx_buffer_size = HEADER_SIZE + 4;
                    }
                    break;

                default:
                    con.tx_buffer_size = HEADER_SIZE + 4;
                    tx_buf[3] = FAIL;
                }
            } else {
                con.tx_buffer_size = HEADER_SIZE + 4;
                tx_buf[3] = FAIL;
            }
        } else {
            con.tx_buffer_size = HEADER_SIZE;
        }
        break;
    case TransactionTypeBUFWrite:
        if ( con.rx_buffer_size >= HEADER_SIZE + 8 ) {
            uint8_t id = rx_buf[0] & 0xFF;
            uint8_t buf_class = ( rx_buf[0] >> 8 ) & 0xFF;
            uint32_t size = rx_buf[1];
            uint32_t value;
            con.tx_buffer_size = HEADER_SIZE + 4;
            if ( size <= con.rx_buffer_size - HEADER_SIZE - 8 ) {
                switch ( buf_class ) {
                case STATIC_CALIBRATIONS_ID:
                case DYNAMIC_CALIBRATIONS_ID:
                    tx_buf[3] = application_api_calibration( camera_id, buf_class, id, COMMAND_SET, &rx_buf[2], size, &value );
                    break;

                default:
                    tx_buf[3] = FAIL;
                }
            } else {
                tx_buf[3] = FAIL;
            }
        } else {
            con.tx_buffer_size = HEADER_SIZE;
        }
        break;
    default:
        con.tx_buffer_size = HEADER_SIZE;
    }
    *tx_buf = con.tx_buffer_size;
    con.tx_buffer_size = ( con.tx_buffer_size + ALIGNMENT_MASK ) & ~ALIGNMENT_MASK;
    con.tx_buffer_inx = 0;
    con.state = STATE_TX_PACKET;
}
#endif //ISP_HAS_STREAM_CONNECTION

void aisp_connection_process( void )
{
#if ISP_HAS_STREAM_CONNECTION
    int res = 0;
    int cnt = 20;
    uint32_t *const buf = (uint32_t *)con.buffer;

    if ( !con.data_read || !con.data_write ) {
        return;
    }

    do {
        switch ( con.state ) {
        case STATE_IDLE:
            res = con.data_read( con.param, &con.buffer[con.rx_buffer_inx], HEADER_SIZE - con.rx_buffer_inx );
            if ( res < 0 ) {
                reset_connection();
                return;
            }
            con.rx_buffer_inx += res;
            if ( con.rx_buffer_inx >= HEADER_SIZE ) {
                con.rx_buffer_size = buf[0];
                if ( con.rx_buffer_size > CONNECTION_BUFFER_SIZE ) {
                    reset_connection();
                    con.state = STATE_SKIP_DATA;
                } else {
                    con.state = STATE_RX_DATA;
                }
            }
            break;
        case STATE_SKIP_DATA:
            res = con.data_read( con.param, &con.buffer[HEADER_SIZE], min(CONNECTION_BUFFER_SIZE - HEADER_SIZE, con.rx_buffer_size - con.rx_buffer_inx) );
            if ( res < 0 ) {
                reset_connection();
                return;
            }
            con.rx_buffer_inx += res;
            if ( con.rx_buffer_inx >= con.rx_buffer_size ) {
                con.tx_buffer_size = HEADER_SIZE;
                *buf = con.tx_buffer_size;
                con.tx_buffer_inx = 0;
                con.state = STATE_TX_PACKET;
            }
            break;
        case STATE_RX_DATA:
            res = con.data_read( con.param, &con.buffer[con.rx_buffer_inx], con.rx_buffer_size - con.rx_buffer_inx );
            if ( res < 0 ) {
                reset_connection();
                return;
            }
            con.rx_buffer_inx += res;
            if ( con.rx_buffer_inx >= con.rx_buffer_size ) {
                process_request();
            }
            break;
        case STATE_TX_PACKET:
            res = con.data_write( con.param, &con.buffer[con.tx_buffer_inx], con.tx_buffer_size - con.tx_buffer_inx );
            if ( res < 0 ) {
                reset_connection();
                return;
            }
            con.tx_buffer_inx += res;
            if ( con.tx_buffer_inx >= con.tx_buffer_size ) {
                AISP_CONNECTION_TRACE( "packet size %ld is transferred\n", con.tx_buffer_size );
                reset_connection();
                return; // this will make sure that FW itself will work as required
            }
            break;
        default:
            res = -1;
            reset_connection();
            return;
        }
    } while ( res > 0 && --cnt );
#endif //ISP_HAS_STREAM_CONNECTION
}

struct task_struct *isp_fw_connections_thread = NULL;

int connection_thread( void *foo )
{
    pr_info("connection_thread start\n");

    aisp_connection_init();

    ctrl_channel_init();

    while ( !ctrl_queue_state ) {
        aisp_connection_process();
    }

    aisp_connection_destroy();

    ctrl_channel_deinit();

    pr_info("connection_thread stop\n");

    return 0;
}
