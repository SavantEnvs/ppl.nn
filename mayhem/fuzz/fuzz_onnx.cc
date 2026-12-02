// libFuzzer harness: ONNX model bytes -> ppl.nn x86 runtime (load, preprocess, create runtime, run).
// Mirrors tools/pplnn.cc: onnx::RuntimeBuilder::LoadModel(buf, len) + SetResources(x86 engine) +
// Preprocess() + CreateRuntime(), then inputs are given concrete shapes and zero data and Run() is called.
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "ppl/common/log.h"
#include "ppl/nn/engines/x86/engine_factory.h"
#include "ppl/nn/engines/x86/options.h"
#include "ppl/nn/models/onnx/runtime_builder_factory.h"
#include "ppl/nn/runtime/runtime.h"

using namespace ppl::nn;
using namespace ppl::common;

// The harness picks input shapes (the model may leave dims unknown, as tools/pplnn.cc does) and
// allocates input buffers on the host; above this many bytes per input it builds the runtime but does
// not run it, so a model that declares a huge input cannot make the harness itself exhaust memory.
static const uint64_t kMaxInputBytes = 16u << 20;

extern "C" int LLVMFuzzerInitialize(int*, char***) {
    // Process-wide, input-independent: silence per-failure LOG(ERROR) output.
    GetCurrentLogger()->SetLogLevel(LOG_LEVEL_FATAL);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    x86::EngineOptions options;
    options.mm_policy = x86::MM_COMPACT;
    std::unique_ptr<Engine> engine(x86::EngineFactory::Create(options));
    if (!engine) {
        return 0;
    }
    engine->Configure(x86::ENGINE_CONF_GRAPH_FUSION, 1);

    std::unique_ptr<onnx::RuntimeBuilder> builder(onnx::RuntimeBuilderFactory::Create());
    if (!builder) {
        return 0;
    }
    if (builder->LoadModel((const char*)data, size, nullptr) != RC_SUCCESS) {
        return 0;
    }

    Engine* engines[] = {engine.get()};
    onnx::RuntimeBuilder::Resources resources;
    resources.engines = engines;
    resources.engine_num = 1;
    if (builder->SetResources(resources) != RC_SUCCESS) {
        return 0;
    }
    if (builder->Preprocess() != RC_SUCCESS) {
        return 0;
    }

    std::unique_ptr<Runtime> runtime(builder->CreateRuntime());
    if (!runtime) {
        return 0;
    }

    for (uint32_t c = 0; c < runtime->GetInputCount(); ++c) {
        auto t = runtime->GetInputTensor(c);
        auto shape = t->GetShape();
        auto dim_count = shape->GetRealDimCount();
        for (uint32_t j = 0; j < dim_count; ++j) {
            if (shape->GetDim(j) == INVALID_DIM_VALUE) {
                shape->SetDim(j, 1);
            }
        }
        uint64_t bytes = shape->CalcBytesIncludingPadding();
        if (bytes > kMaxInputBytes) {
            return 0;
        }
        if (bytes == 0) {
            continue;
        }
        std::vector<uint8_t> buffer(bytes, 0);
        TensorShape src_desc = *shape;
        src_desc.SetDataFormat(DATAFORMAT_NDARRAY);
        if (t->ConvertFromHost(buffer.data(), src_desc) != RC_SUCCESS) {
            return 0;
        }
    }

    runtime->Run();
    return 0;
}
