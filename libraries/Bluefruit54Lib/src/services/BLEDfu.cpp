/**************************************************************************/
/*!
    @file     BLEDfu.cpp
    @author   hathach (tinyusb.org)

    @section LICENSE

    Software License Agreement (BSD License)

    Copyright (c) 2018, Adafruit Industries (adafruit.com)
    All rights reserved.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions are met:
    1. Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.
    2. Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in the
    documentation and/or other materials provided with the distribution.
    3. Neither the name of the copyright holders nor the
    names of its contributors may be used to endorse or promote products
    derived from this software without specific prior written permission.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS ''AS IS'' AND ANY
    EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
    WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
    DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER BE LIABLE FOR ANY
    DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
    (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
    LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
    ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
    (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
    SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/
/**************************************************************************/

#include "bluefruit.h"

#define DFU_REV_APPMODE     0x0001

/* DFU Serivce : 00001530-1212-EFDE-1523-785FEABCD123
 * DFU Control : 00001531-1212-EFDE-1523-785FEABCD123
 * DFU Packet  : 00001532-1212-EFDE-1523-785FEABCD123
 * DFU Revision: 00001534-1212-EFDE-1523-785FEABCD123
 */

const uint8_t UUID128_SVC_DFU_OTA[16] =
{
    0x23, 0xD1, 0xBC, 0xEA, 0x5F, 0x78, 0x23, 0x15,
    0xDE, 0xEF, 0x12, 0x12, 0x30, 0x15, 0x00, 0x00
};


const uint8_t UUID128_CHR_DFU_CONTROL[16] =
{
    0x23, 0xD1, 0xBC, 0xEA, 0x5F, 0x78, 0x23, 0x15,
    0xDE, 0xEF, 0x12, 0x12, 0x31, 0x15, 0x00, 0x00
};

const uint8_t UUID128_CHR_DFU_PACKET[16] =
{
    0x23, 0xD1, 0xBC, 0xEA, 0x5F, 0x78, 0x23, 0x15,
    0xDE, 0xEF, 0x12, 0x12, 0x32, 0x15, 0x00, 0x00
};

const uint8_t UUID128_CHR_DFU_REVISON[16] =
{
    0x23, 0xD1, 0xBC, 0xEA, 0x5F, 0x78, 0x23, 0x15,
    0xDE, 0xEF, 0x12, 0x12, 0x34, 0x15, 0x00, 0x00
};

static void bledfu_control_wr_authorize_cb(uint16_t conn_hdl, BLECharacteristic* chr, ble_gatts_evt_write_t* request)
{
  if ( (request->handle == chr->handles().value_handle)  &&
       (request->op != BLE_GATTS_OP_PREP_WRITE_REQ)     &&
       (request->op != BLE_GATTS_OP_EXEC_WRITE_REQ_NOW) &&
       (request->op != BLE_GATTS_OP_EXEC_WRITE_REQ_CANCEL))
  {
    BLEConnection* conn = Bluefruit.Connection(conn_hdl);

    ble_gatts_rw_authorize_reply_params_t reply = { .type = BLE_GATTS_AUTHORIZE_TYPE_WRITE };

    if ( !chr->notifyEnabled(conn_hdl) )
    {
      reply.params.write.gatt_status = BLE_GATT_STATUS_ATTERR_CPS_CCCD_CONFIG_ERROR;
      sd_ble_gatts_rw_authorize_reply(conn_hdl, &reply);
      return;
    }

    reply.params.write.gatt_status = BLE_GATT_STATUS_SUCCESS;
    sd_ble_gatts_rw_authorize_reply(conn_hdl, &reply);

    enum { START_DFU  = 1 };
    if ( request->data[0] == START_DFU )
    {
      // The peer's address and bond keys are not handed over: the bootloader expects them at another
      // address and in another order than on the nRF52. It advertises openly without them.

      // Initiate DFU Sequence and reboot into DFU OTA mode
      Bluefruit.Advertising.restartOnDisconnect(false);
      conn->disconnect();

      // Bootloader starts its own BLE stack after the reset (DFU_MAGIC_OTA_RESET)
      enum { DFU_OTA_MAGIC = 0xA8 };

      sd_power_gpregret_clr(0, 0xFF);
      VERIFY_STATUS( sd_power_gpregret_set(0, DFU_OTA_MAGIC), );
      NVIC_SystemReset();
    }
  }
}

BLEDfu::BLEDfu(void)
 : BLEService(UUID128_SVC_DFU_OTA), _chr_control(UUID128_CHR_DFU_CONTROL)
{

}

err_t BLEDfu::begin(void)
{
  // Invoke base class begin()
  VERIFY_STATUS( BLEService::begin() );

  // No need to keep packet & revision characteristics
  BLECharacteristic chr_packet(UUID128_CHR_DFU_PACKET);
  chr_packet.setTempMemory();
  chr_packet.setProperties(CHR_PROPS_WRITE_WO_RESP);
  chr_packet.setMaxLen(20);
  VERIFY_STATUS( chr_packet.begin() );

  _chr_control.setProperties(CHR_PROPS_WRITE | CHR_PROPS_NOTIFY);
  _chr_control.setMaxLen(23);
  _chr_control.setWriteAuthorizeCallback(bledfu_control_wr_authorize_cb);
  VERIFY_STATUS( _chr_control.begin() );

  BLECharacteristic chr_revision(UUID128_CHR_DFU_REVISON);
  chr_revision.setTempMemory();
  chr_revision.setProperties(CHR_PROPS_READ);
  chr_revision.setFixedLen(2);
  VERIFY_STATUS( chr_revision.begin());
  chr_revision.write16(DFU_REV_APPMODE);

  return ERROR_NONE;
}
