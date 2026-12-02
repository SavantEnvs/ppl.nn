// libFuzzer harness: quantization JSON (pplnn --quant-file) -> QuantParamParser::ParseBuffer.
// The engine-facing route (cuda Engine::Configure(ENGINE_CONF_SET_QUANT_INFO, buf, size)) needs a GPU;
// it forwards the buffer and its size unchanged to this parser, which is what the harness calls.
#include <cstdint>
#include <vector>

#include "ppl/common/log.h"
#include "ppl/nn/quantization/quant_param_parser.h"

using namespace ppl::nn;

extern "C" int LLVMFuzzerInitialize(int*, char***) {
    ppl::common::GetCurrentLogger()->SetLogLevel(ppl::common::LOG_LEVEL_FATAL);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    // Exact-size heap copy (not NUL-terminated) so an over-read past `size` is caught by ASan.
    std::vector<char> buf(data, data + size);
    QuantParamInfo info;
    QuantParamParser::ParseBuffer(buf.data(), buf.size(), &info);
    return 0;
}
