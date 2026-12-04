/**
 * $Id: $
 *
 * @brief Red Pitaya Scpi server SCPI
 *
 * @Author Red Pitaya
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 *
 */

#ifndef SCPI_PARSER_EXT_H_
#define SCPI_PARSER_EXT_H_

#include <span>
#include <vector>
#include "scpi/scpi.h"
#include "uart_protocol.h"

#define CHECK_ERROR \
    if (error)      \
        return result;

#define CHECK_ERROR_PTR \
    if (*error)         \
        return result;

struct user_context_t {
    int fd = -1;
    bool binary_format = false;
    bool little_endian = false;
    std::vector<uint8_t> buffer;
};

int SCPI_Error(scpi_t* context, int_fast16_t err);

size_t writeDataEx(scpi_t* context, const char* data, size_t len, bool* error);
size_t SCPI_Write(scpi_t* context, const char* data, size_t len);
size_t SCPI_WriteUartProtocol(scpi_t* context, const char* data, size_t len);

scpi_result_t SCPI_Reset(scpi_t* context);
scpi_result_t SCPI_Flush(scpi_t* context);
scpi_result_t SCPI_Control(scpi_t* context, scpi_ctrl_name_t ctrl, scpi_reg_val_t val);
scpi_result_t SCPI_SystemCommTcpipControlQ(scpi_t* context);
scpi_result_t SCPI_SystemErrorNextQEx(scpi_t* context);
scpi_result_t SCPI_SystemErrorCountQEx(scpi_t* context);
scpi_result_t SCPI_CoreClsEx(scpi_t* context);

scpi_bool_t SCPI_ParamUInt8(scpi_t* context, uint8_t* value, scpi_bool_t mandatory);
// Up to `capacity` numbers into `data`, their count in *size; false when there are more (the buffer
// would overflow).
scpi_bool_t SCPI_ParamBufferFloat(scpi_t* context, float* data, uint32_t* size, uint32_t capacity, scpi_bool_t mandatory);
scpi_bool_t SCPI_ParamBufferUInt8(scpi_t* context, uint8_t* data, uint32_t* size, scpi_bool_t mandatory);

size_t SCPI_ResultBufferInt16(scpi_t* context, const int16_t* data, size_t size, bool* error);
size_t SCPI_ResultBufferSpanInt16(scpi_t* context, const std::vector<std::span<int16_t>>* data, bool* error);
size_t SCPI_ResultBufferUInt8(scpi_t* context, const uint8_t* data, size_t size, bool* error);
size_t SCPI_ResultBufferFloat(scpi_t* context, const float* data, uint32_t size, bool* error);

size_t writeBinHeader(scpi_t* context, uint32_t numElems, size_t sizeOfElem, bool* error);

UARTProtocol* getUARTProtocol();

#endif /* SCPI_PARSER_EXT_H_ */
