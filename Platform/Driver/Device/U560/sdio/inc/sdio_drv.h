/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : sdio_drv.h
Description : SDIO host and card driver interfaces.
History:
***************************************************************************/

/******************************************************************************
* Copyright (C) 2013 - 2022 Xilinx, Inc.  All rights reserved.
* Copyright (c) 2022 - 2023 Advanced Micro Devices, Inc. All Rights Reserved.
* SPDX-License-Identifier: MIT
******************************************************************************/

/*****************************************************************************/
/**
*
* @file sdio_drv.h
* @addtogroup sdio Overview
* @{
*
* The sdio_drv.h header file contains the identifiers and basic HW access driver
* functions (or  macros) that can be used to access the device. Other driver
* functions are defined in sdio_hal.h.
*
* MODIFICATION HISTORY:
*
* Ver   Who    Date     Changes
* ----- ---    -------- -----------------------------------------------
*
******************************************************************************/

/** @cond INTERNAL */
#ifndef SDIO_DRV_H_
#define SDIO_DRV_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "sdio_hal.h"

int32_t Sdio_Drv_SdCardInitialize(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_MmcCardInitialize(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_SdioCardInitialize(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_IdentifyCard(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_CmdTransfer(SdioDrvIns *InstancePtr, uint32_t Cmd, uint32_t Arg, uint32_t BlkCnt);
int32_t Sdio_Drv_SetupTransfer(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_Read(SdioDrvIns *InstancePtr, uint32_t Arg, uint32_t BlkCnt, uint8_t *Buff);
int32_t Sdio_Drv_Write(SdioDrvIns *InstancePtr, uint32_t Arg, uint32_t BlkCnt, const uint8_t *Buff);
int32_t Sdio_Drv_CheckTransferComplete(SdioDrvIns *InstancePtr);
void Sdio_Drv_Identify_UhsMode(SdioDrvIns *InstancePtr, uint8_t *ReadBuff);
int32_t Sdio_Drv_DllReset(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_Switch_Voltage(SdioDrvIns *InstancePtr);
void Sdio_Drv_SetupADMA2DescTbl64Bit(SdioDrvIns *InstancePtr, uint32_t BlkCnt);
void Sdio_Drv_SetupADMA2DescTbl(SdioDrvIns *InstancePtr, uint32_t BlkCnt, const uint8_t *Buff);
void Sdio_Drv_DllRstCtrl(SdioDrvIns *InstancePtr, uint8_t EnRst);
void Sdio_Drv_ConfigTapDelay(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_Execute_Tuning(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_RunSdioUhsTuning(SdioDrvIns *InstancePtr);
void Sdio_Drv_Setup32ADMA2DescTbl(SdioDrvIns *InstancePtr, uint32_t BlkCnt, const uint8_t *Buff);
void Sdio_Drv_Setup64ADMA2DescTbl(SdioDrvIns *InstancePtr, uint32_t BlkCnt, const uint8_t *Buff);
uint32_t Sdio_Drv_FrameCmd(SdioDrvIns *InstancePtr, uint32_t Cmd);
void Sdio_Drv_SetTapDelay(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_CheckResetDone(SdioDrvIns *InstancePtr, uint8_t Value);
int32_t Sdio_Drv_CheckVoltage18(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_SetupCmd(SdioDrvIns *InstancePtr, uint32_t Arg, uint32_t BlkCnt);
void Sdio_Drv_SetExecTuning(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_CheckCardDetect(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_CardReset(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_CardIfCond(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_CardOpCond(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_GetCardId(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_GetCsd(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_CardSetVoltage18(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_SdModeInit(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_SdCardEnum(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_MmcCardEnum(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_MmcModeInit(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_EmmcModeInit(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_ResetConfig(SdioDrvIns *InstancePtr);
void Sdio_Drv_HostConfig(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_Reset(SdioDrvIns *InstancePtr, uint8_t Value);
void Sdio_Drv_DisableBusPower(SdioDrvIns *InstancePtr);
void Sdio_Drv_EnableBusPower(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_CheckBusIdle(SdioDrvIns *InstancePtr, uint32_t Value);
int32_t Sdio_Drv_CheckBusHigh(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_SetupVoltageSwitch(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_AutoTuning(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_SetClock(SdioDrvIns *InstancePtr, uint32_t SelFreq);
uint32_t Sdio_Drv_CalcClock(SdioDrvIns *InstancePtr, uint32_t SelFreq);
int32_t Sdio_Drv_LogDisable(SdioDrvIns *InstancePtr, uint8_t on_off);
int32_t Sdio_Drv_EnableClock(SdioDrvIns *InstancePtr, uint16_t ClockReg);
void Sdio_Drv_changeInputClock(SdioDrvIns *InstancePtr, uint32_t inputClk);
int32_t Sdio_Drv_CheckTransferDone(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_Change_SdBusSpeed(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_Change_MmcBusSpeed(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_CalcBusSpeed(SdioDrvIns *InstancePtr, uint32_t *Arg);
void Sdio_Drv_SetupReadDma(SdioDrvIns *InstancePtr, uint16_t BlkCnt, uint16_t BlkSize, uint8_t *Buff);
void Sdio_Drv_SetupWriteDma(SdioDrvIns *InstancePtr, uint16_t BlkCnt, uint16_t BlkSize, const uint8_t *Buff);
int32_t Sdio_Drv_SetVoltage18(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_SendCmd(SdioDrvIns *InstancePtr, uint32_t Cmd);
void Sdio_Drv_IdentifyEmmcMode(SdioDrvIns *InstancePtr, const uint8_t *ExtCsd);
int32_t Sdio_Drv_CheckEmmcTiming(SdioDrvIns *InstancePtr, uint8_t *ExtCsd);
void Sdio_Drv_ConfigPower(SdioDrvIns *InstancePtr);
void Sdio_Drv_ConfigDma(SdioDrvIns *InstancePtr);
void Sdio_Drv_ConfigInterrupt(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_InitTransferIrqWait(SdioDrvIns *InstancePtr);
void Sdio_Drv_DisableTransferIrqWait(SdioDrvIns *InstancePtr);
void Sdio_Drv_SetSdClkGate(SdioDrvIns *InstancePtr, uint32_t Enable);
void Sdio_Drv_NotifyIrq(SdioDrvIns *InstancePtr, uint16_t Events);
int32_t Sdio_Drv_SendErase(SdioDrvIns *InstancePtr);
int32_t Sdio_Drv_SetEndAddr(SdioDrvIns *InstancePtr, uint32_t EndAddr);
int32_t Sdio_Drv_SetStartAddr(SdioDrvIns *InstancePtr, uint32_t StartAddr);
uint32_t Sdio_WaitForEvent(uint32_t RegAddr, uint32_t EventMask, uint32_t Event, uint32_t Timeout);
uint32_t Sdio_WaitForEvents(uint32_t EventsRegAddr, uint32_t EventsMask, uint32_t WaitEvents,uint32_t Timeout, uint32_t* Events);
uint32_t sdio_Sleep(unsigned long useconds);

#ifdef __cplusplus
}
#endif

#endif
/** @endcond */
/** @} */
